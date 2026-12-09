"""Cookbook recipes and runnable repository examples for the CDAL & BSX Hub site."""

from __future__ import annotations

import json
from pathlib import Path


def _read_capped(path: Path, lang: str, cap: int = 8192) -> str:
    raw = path.read_text(encoding="utf-8", errors="replace")
    if len(raw) <= cap:
        return raw
    comment = "--" if lang == "lua" else (";" if lang == "ini" else "//")
    return raw[:cap] + f"\n{comment} ... truncated at {cap} bytes (see {path.name} in repo for full file)\n"


def _load_cookbook_files(root: Path, folder: str, specs: list[tuple[str, str]]) -> list[dict]:
    base = root / "bsx" / "lua" / "cookbook" / folder
    files = []
    for fname, lang in specs:
        fpath = base / fname
        if fpath.is_file():
            files.append({"name": fname, "lang": lang, "code": fpath.read_text(encoding="utf-8", errors="replace")})
    return files


def build_recipes(root: Path) -> list[dict]:
    """Modder cookbook recipes using BSX Lua 1-9 and CDAL/BSX C/C++ APIs."""
    ra_files = _load_cookbook_files(root, "resume_anywhere", [("main.lua", "lua"), ("script.json", "json"), ("settings.ini", "ini")])
    smt_files = _load_cookbook_files(root, "smart_memory_trim", [("main.lua", "lua"), ("script.json", "json"), ("settings.ini", "ini")])
    ph_files = _load_cookbook_files(root, "perf_hud", [("main.lua", "lua"), ("script.json", "json"), ("settings.ini", "ini")])
    dps_files = _load_cookbook_files(root, "dps_meter", [("main.lua", "lua"), ("themes.lua", "lua"), ("script.json", "json"), ("settings.ini", "ini")])
    lp_files = _load_cookbook_files(root, "load_profiler", [("main.lua", "lua"), ("script.json", "json")])
    flq_files = _load_cookbook_files(root, "fastload_qol", [("main.lua", "lua"), ("script.json", "json")])
    sc_files = _load_cookbook_files(root, "spellcraft_enchants", [("main.lua", "lua"), ("presets.lua", "lua"), ("catalogs.lua", "lua"), ("gizmo.lua", "lua"), ("ui_studio.lua", "lua"), ("ui_assets.lua", "lua"), ("script.json", "json"), ("settings.ini", "ini")])
    psp_files = _load_cookbook_files(root, "photo_studio_pose", [("main.lua", "lua"), ("pose_catalog.lua", "lua"), ("gizmo_math.lua", "lua"), ("studio_lights.lua", "lua"), ("studio_presets.lua", "lua"), ("script.json", "json"), ("settings.ini", "ini")])
    ft_files = _load_cookbook_files(root, "fast_travel_bookmarks", [("main.lua", "lua"), ("script.json", "json")])
    ap_files = _load_cookbook_files(root, "auto_potion_lifesaver", [("main.lua", "lua"), ("script.json", "json")])
    fg_files = _load_cookbook_files(root, "fishing_gathering_qol", [("main.lua", "lua"), ("script.json", "json")])
    gm_files = _load_cookbook_files(root, "godmode_sandbox", [("main.lua", "lua"), ("script.json", "json"), ("settings.ini", "ini")])

    return [
        {
            "id": "recipe_photo_studio_pose",
            "title": "Recipe: Photo Studio Pose (15-Language API 9 Suite + PhotoPoseBridge)",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "changes",
            "lua_api": 9,
            "uses": ["ui", "hud", "camera", "snapshots", "positions", "world", "bus", "server_commands"],
            "description": "4-tab localized (15-language) Photo Studio suite with 4,806 archive .paa poses, timeline scrub, 23 native emotions, LookAt, 19-bone gizmo and Free-Hand IK, 3 movable Studio Lights, wind/cloth overrides, composition grid, and full-scene JSON presets paired with PhotoPoseBridge over BSX.Lua.Bus/1.",
            "path": "bsx/lua/cookbook/photo_studio_pose",
            "files": psp_files,
        },
        {
            "id": "recipe_resume_anywhere",
            "title": "Recipe: Resume Anywhere (Save Location & Auto-Teleport)",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "changes",
            "lua_api": 7,
            "uses": ["ui", "player", "snapshots", "positions", "world", "server_commands"],
            "description": "Saves exact XYZ (plus optional time/weather) to data/last_location.json and CoSave, guards map fast-travel via e.follows_save, probes rock/prop surfaces with game.world.raycast_segment plus a post-resume anti-clip check, and hides terrain streaming behind a FastLoad-safe bsx.draw + bsx.tween fade curtain.",
            "path": "bsx/lua/cookbook/resume_anywhere",
            "files": ra_files,
        },
        {
            "id": "recipe_smart_memory_trim",
            "title": "Recipe: Smart Auto Memory Trimmer (Safe Lua)",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "safe",
            "lua_api": 7,
            "uses": [],
            "description": "Zero-address Safe Lua mod that trims cold pages cleanly after loads (world_ready), on title screen, after Alt-Tab idle, or above a configurable RAM threshold out of combat, with a live F10 RAM meter and Ctrl+F8 manual trigger.",
            "path": "bsx/lua/cookbook/smart_memory_trim",
            "files": smt_files,
        },
        {
            "id": "recipe_smart_memory_trim_cpp",
            "title": "Recipe: Smart Auto Memory Trimmer (C++ BSX Plugin)",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "native_cpp",
            "tier": "native_sdk",
            "lua_api": 0,
            "uses": ["bsx.h"],
            "description": "Patch-proof native BSX API 3 plugin (zero CDAL IDs) that trims cold working-set pages at world_ready, title_screen, Alt-Tab idle, and high-RAM thresholds behind a 30s cooldown, logging exact before/after MB to BSX/bsx.log.",
            "path": "cookbook/smart_memory_trim_cpp",
            "files": [
                {"name": "smart_memory_trim.cpp", "lang": "cpp", "code": """#include <bsx/bsx.h>
#include <windows.h>
#include <psapi.h>
#include <algorithm>
#include <atomic>
#include <cstdio>

static const bsx_interface* g_bsx = nullptr;
static std::atomic<ULONGLONG> g_last_trim_ms{0};
static ULONGLONG g_unfocused_since_ms = 0;
static bool g_alt_tab_trimmed = false;

static constexpr ULONGLONG kCooldownMs = 30000;
static constexpr ULONGLONG kAltTabDelayMs = 15000;
static constexpr ULONGLONG kAutoThresholdIntervalMs = 300000;
static constexpr SIZE_T kThresholdMb = 8192;

static bool window_is_focused() {
    HWND fg = GetForegroundWindow();
    if (!fg) return false;
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}

static bool query_ws_mb(double& out_mb) {
    PROCESS_MEMORY_COUNTERS_EX pmc{};
    pmc.cb = sizeof(pmc);
    if (!K32GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc))) {
        return false;
    }
    out_mb = static_cast<double>(pmc.WorkingSetSize) / (1024.0 * 1024.0);
    return true;
}

static void trim_now(const char* cause, ULONGLONG min_interval_ms) {
    const ULONGLONG now = GetTickCount64();
    const ULONGLONG prev = g_last_trim_ms.load();
    if (prev != 0 && (now - prev) < std::max(min_interval_ms, kCooldownMs)) return;

    double before_mb = 0.0, after_mb = 0.0;
    if (!query_ws_mb(before_mb)) return;
    if (!SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1))) return;
    if (!query_ws_mb(after_mb)) after_mb = before_mb;
    g_last_trim_ms.store(now);

    char msg[160];
    std::snprintf(msg, sizeof msg, "[%s] Working set %.0f -> %.0f MB (released %.0f MB)",
                  cause, before_mb, after_mb, std::max(0.0, before_mb - after_mb));
    g_bsx->log(g_bsx->self, BSX_LOG_INFO, msg);
}

static void on_world_ready(uint32_t, const void*, void*) { trim_now("world_ready", kCooldownMs); }
static void on_title_screen(uint32_t, const void*, void*) { trim_now("title_screen", kCooldownMs); }

static ULONGLONG g_last_poll_ms = 0;

static void on_frame(uint32_t, const void*, void*) {
    const ULONGLONG now = GetTickCount64();
    if (g_last_poll_ms != 0 && (now - g_last_poll_ms) < 2000) return;
    g_last_poll_ms = now;
    if (window_is_focused()) {
        g_unfocused_since_ms = 0;
        g_alt_tab_trimmed = false;
    } else if (!g_alt_tab_trimmed) {
        if (g_unfocused_since_ms == 0) g_unfocused_since_ms = now;
        if ((now - g_unfocused_since_ms) >= kAltTabDelayMs) {
            trim_now("alt_tab", kCooldownMs);
            g_alt_tab_trimmed = true;
            return;
        }
    }

    double ws_mb = 0.0;
    if (query_ws_mb(ws_mb) && ws_mb >= static_cast<double>(kThresholdMb)) {
        trim_now("threshold", kAutoThresholdIntervalMs);
    }
}

static const bsx_plugin_info g_info = {
    sizeof(bsx_plugin_info), BSX_API_VERSION, "Smart Memory Trim", "1.0.0", "CDAL Cookbook",
    nullptr, 0, nullptr, nullptr, 0, BSX_API_VERSION
};

BSX_EXPORT const bsx_plugin_info* bsx_plugin_query(void) { return &g_info; }

BSX_EXPORT int bsx_plugin_load(const bsx_interface* iface) {
    g_bsx = iface;
    iface->subscribe(iface->self, BSX_EVENT_WORLD_READY, on_world_ready, nullptr);
    iface->subscribe(iface->self, BSX_EVENT_TITLE_SCREEN, on_title_screen, nullptr);
    iface->subscribe(iface->self, BSX_EVENT_FRAME, on_frame, nullptr);
    iface->log(iface->self, BSX_LOG_INFO, "Smart Memory Trim loaded (zero CDAL IDs, 30s cooldown)");
    return 1;
}"""},
            ],
        },
        {
            "id": "recipe_hotkey_toast",
            "title": "Recipe: Hotkey + Corner Toast + Chime",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "safe",
            "lua_api": 4,
            "uses": ["ui"],
            "description": "Bind a safe global hotkey, trigger a styled corner toast notification, and play a WAV chime from data/chime.wav.",
            "path": "cookbook/hotkey_toast",
            "files": [
                {"name": "main.lua", "lang": "lua", "code": """-- Hotkey + Corner Toast + Audio Chime (Safe tier, Lua API 4+)
bsx.hotkey("Ctrl+F8", function()
    bsx.ui.toast("Quick check triggered!", { level = "ok", duration_ms = 2200 })
    local voice, err = bsx.audio.play("chime.wav", { volume = 0.85 })
    if not voice then
        bsx.log("Audio skipped: " .. tostring(err))
    end
end)"""},
                {"name": "script.json", "lang": "json", "code": '{\n  "name": "Hotkey Toast Recipe",\n  "version": "1.0.0",\n  "lua_api": 4,\n  "changes": false,\n  "uses": ["ui"]\n}'},
            ],
        },
        {
            "id": "recipe_item_spawner",
            "title": "Recipe: Searchable Item Spawner UI",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "changes",
            "lua_api": 5,
            "uses": ["ui", "definitions", "inventory", "server_commands"],
            "description": "Build a dark crimson ImGui panel with live English/Korean substring search (game.items.search), category filtering, and one-click item spawning.",
            "path": "cookbook/item_spawner",
            "files": [
                {"name": "main.lua", "lang": "lua", "code": """-- Themed Searchable Item Browser + Spawner (Lua API 5 / BSX.Lua.UI/5)
local panel = bsx.ui.panel("Item Spawner")
panel:set_theme({ accent = "#D7263D", child_bg = "#141318" })

local query, grant_qty = "", 1
local matches, labels = {}, {}
local list_id

local function refresh()
    matches = game.items.search(query, 60, 0) or {}
    labels = {}
    for _, it in ipairs(matches) do
        labels[#labels + 1] = string.format("%d | %s", it.id, it.name)
    end
    if list_id then panel:set_items(list_id, labels, 1) end
end

panel:input_text("Filter", query, function(v)
    query = v or ""
    refresh()
end)
panel:slider("Quantity", 1, 50, grant_qty, function(v) grant_qty = math.floor(v) end)
list_id = panel:listbox("Matching Items", labels, { height = 220 }, function(idx)
    local item = matches[idx]
    if not item then return end
    local ok, err = game.inventory.add(item.id, grant_qty)
    bsx.ui.toast(ok and ("Added " .. item.name) or tostring(err), { level = ok and "ok" or "warn" })
end)

bsx.on("world_ready", refresh)"""},
                {"name": "script.json", "lang": "json", "code": '{\n  "name": "Searchable Item Spawner",\n  "version": "1.0.0",\n  "lua_api": 5,\n  "changes": true,\n  "uses": ["ui", "definitions", "inventory", "server_commands"]\n}'},
            ],
        },
        {
            "id": "recipe_tweak_pack",
            "title": "Recipe: Data-Only Balance Pack",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "data_only",
            "tier": "data_only",
            "lua_api": 5,
            "uses": ["server_commands"],
            "description": "Override stack sizes, stamina drain, gathering drops, and parry timing hooks declaratively using tweaks.json schema_version 2 without writing Lua.",
            "path": "cookbook/data_only_tweak_pack",
            "files": [
                {"name": "tweaks.json", "lang": "json", "code": '{\n  "schema_version": 2,\n  "description": "QoL stack & stamina balance preset",\n  "items": {\n    "1980": {\n      "name": "Healing Potion Stack",\n      "max_stack": 999\n    }\n  },\n  "gameplay": {\n    "stamina_cost_scale": 0.65,\n    "craft_cost_scale": 0.5,\n    "gather_multiplier": 2,\n    "ammo_saving": true\n  },\n  "hooks": [\n    {\n      "channel": "on_parry_window",\n      "mult": 1.35,\n      "add": 0.0,\n      "priority": 0,\n      "enabled": true\n    }\n  ]\n}'},
                {"name": "script.json", "lang": "json", "code": '{\n  "name": "Data-Only QoL Preset",\n  "version": "1.0.0",\n  "lua_api": 5,\n  "data_only": true,\n  "changes": true,\n  "uses": ["server_commands"]\n}'},
            ],
        },
        {
            "id": "recipe_photo_mode",
            "title": "Recipe: Photo Studio (Free Cam, FOV, Time)",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "changes",
            "lua_api": 4,
            "uses": ["ui", "world", "server_commands"],
            "description": "Full screenshot controller with toggleable Free Cam, FOV/Roll sliders, world pause/time-of-day sliders, and weather reset.",
            "path": "cookbook/photo_mode",
            "files": [
                {"name": "main.lua", "lang": "lua", "code": """-- Photo Mode Controller (Lua API 4+, Changes tier)
local p = bsx.ui.panel("Photo Studio")

p:checkbox("Enable Free Cam", game.camera.free_cam() or false, function(on)
    game.camera.set_free_cam(on)
end)
p:slider("Camera Speed", 1, 80, game.camera.free_cam_speed() or 12, function(v)
    game.camera.set_free_cam_speed(v)
end)
p:slider("Field of View", 35, 110, game.camera.fov() or 60, function(v)
    game.camera.set_fov(v)
end)
p:slider("Camera Roll (deg)", -45, 45, game.camera.roll() or 0, function(v)
    game.camera.set_roll(v)
end)
p:separator()
p:slider("Hour of Day", 0, 23, 12, function(h)
    game.world.set_time(math.floor(h), 0, 0, true)
end)
p:button("Clear Weather", function()
    game.world.set_weather({ rain = 0.0, snow = 0.0, precipitation = 0.0, humidity = 0.2, cloudiness = 0.05, fog = 0.0, cloud_density = 0.0, cloud_alpha = 0.0, sun_brightness = 1.0, wetness = 0.0, dust = 0.0 })
end)
p:same_line()
p:button("Reset All", function()
    game.camera.set_free_cam(false)
    game.camera.set_fov()
    game.camera.set_roll(0)
    game.world.reset_weather()
end)"""},
                {"name": "script.json", "lang": "json", "code": '{\n  "name": "Photo Studio Recipe",\n  "version": "1.0.0",\n  "lua_api": 4,\n  "changes": true,\n  "uses": ["ui", "world", "server_commands"]\n}'},
            ],
        },
        {
            "id": "recipe_combat_hud",
            "title": "Recipe: Pinned Combat Tally HUD + CoSave",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "safe",
            "lua_api": 4,
            "uses": ["ui", "player"],
            "description": "Pinned HUD widget counting player hits/defeats across save reloads using bsx.save (CoSave) and BSX combat events.",
            "path": "cookbook/combat_hud_cosave",
            "files": [
                {"name": "main.lua", "lang": "lua", "code": """-- Pinned Combat Tally HUD persisted in CoSave (Safe tier, Lua API 4+)
local hud = bsx.ui.hud("Combat Tally", { x = 24, y = 24, alpha = 0.85 })
local lbl = hud:text("Hits: 0  |  Defeats: 0")
local hits, kills = 0, 0

local function sync_ui()
    hud:set_text(lbl, string.format("Hits: %d  |  Defeats: %d", hits, kills))
end

bsx.on("save_loaded", function()
    hits = tonumber(bsx.save.get("hits")) or 0
    kills = tonumber(bsx.save.get("kills")) or 0
    sync_ui()
end)

bsx.on("hit", function(e)
    local player = game.player()
    if player and tostring(e.attacker_key) == tostring(player) then
        hits = hits + 1
        bsx.save.set("hits", hits)
        sync_ui()
    end
end)

bsx.on("death", function(e)
    local player = game.player()
    if player and tostring(e.source_key) == tostring(player) then
        kills = kills + 1
        bsx.save.set("kills", kills)
        sync_ui()
    end
end)"""},
                {"name": "script.json", "lang": "json", "code": '{\n  "name": "Combat Tally HUD",\n  "version": "1.0.0",\n  "lua_api": 4,\n  "changes": false,\n  "uses": ["ui", "player"]\n}'},
            ],
        },
        {
            "id": "recipe_mcm_settings",
            "title": "Recipe: Mod Configuration Menu (bsx.ui.mcm)",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "safe",
            "lua_api": 4,
            "uses": ["ui"],
            "description": "Build a schema-driven settings menu that automatically reads and persists choices losslessly to your mod's settings.ini via config.save().",
            "path": "cookbook/mcm_settings",
            "files": [
                {"name": "main.lua", "lang": "lua", "code": """-- Declarative Mod Settings Menu + Persistent settings.ini
local mcm = bsx.ui.mcm({ title = "My Mod Options", section = "General" }, {
    { type = "section", label = "Behavior", open = true },
    { type = "checkbox", key = "Enabled", label = "Enable Mod", default = true },
    { type = "slider", key = "Scale", label = "Effect Scale", min = 0.5, max = 3.0, default = 1.0 },
    { type = "hotkey", key = "ToggleKey", label = "Toggle Hotkey", default = "F7" },
    { type = "button", label = "Save to settings.ini", on_click = function()
        local ok, err = config.save()
        bsx.ui.toast(ok and "Saved settings.ini" or tostring(err), { level = ok and "ok" or "fail" })
    end }
})"""},
                {"name": "settings.ini", "lang": "ini", "code": "[General]\nEnabled=true\nScale=1.0\nToggleKey=F7\n"},
                {"name": "script.json", "lang": "json", "code": '{\n  "name": "MCM Settings Recipe",\n  "version": "1.0.0",\n  "lua_api": 4,\n  "uses": ["ui"]\n}'},
            ],
        },
        {
            "id": "recipe_cross_mod_bus",
            "title": "Recipe: Cross-Mod Event Bus & Service Export",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "safe",
            "lua_api": 4,
            "uses": ["bus"],
            "description": "Publish typed messages between scripts via bsx.bus, expose synchronous providers with bsx.bus.provide, and export helper APIs via bsx.export.",
            "path": "cookbook/cross_mod_bus",
            "files": [
                {"name": "main.lua", "lang": "lua", "code": """-- Cross-Mod Event Bus + Exported Function API (Lua API 4+)
bsx.bus.provide("my_mod.get_version", function(req)
    return { api = 4, tag = (req and req.tag) or "release" }
end)

bsx.bus.on("weather_preset:applied", function(payload)
    bsx.log("Another mod changed weather preset -> " .. tostring(payload and payload.name))
end)

bsx.export("ping", function(caller)
    return "pong from my_mod -> " .. tostring(caller)
end)

-- Calling from another script:
-- local ok, info = bsx.bus.call("my_mod.get_version", { tag = "check" })
-- local other = bsx.mods.get("my_mod")"""},
                {"name": "script.json", "lang": "json", "code": '{\n  "name": "Cross-Mod Bus Recipe",\n  "version": "1.0.0",\n  "lua_api": 4,\n  "uses": ["bus"]\n}'},
            ],
        },
        {
            "id": "recipe_gameplay_hook",
            "title": "Recipe: Composable Gameplay Multiplier Hook",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "changes",
            "lua_api": 4,
            "uses": ["ui", "server_commands"],
            "description": "Register priority-ordered additive/multiplicative gameplay hooks with game.hooks.add so multiple mods combine cleanly without overwriting.",
            "path": "cookbook/gameplay_hook",
            "files": [
                {"name": "main.lua", "lang": "lua", "code": """-- Composable Priority Hook via game.hooks (Lua API 4+, Changes tier)
local parry_hook
local active = false

local panel = bsx.ui.panel("Gameplay Hook Demo")
panel:checkbox("Widen Parry Window (+35%)", active, function(on)
    active = on
    if parry_hook then
        parry_hook:off()
        parry_hook = nil
    end
    if on then
        local h, err = game.hooks.add("on_parry_window", { mult = 1.35, add = 0.0, priority = 10 })
        if h then
            parry_hook = h
        else
            bsx.ui.toast("Hook failed: " .. tostring(err), { level = "fail" })
        end
    end
end)"""},
                {"name": "script.json", "lang": "json", "code": '{\n  "name": "Gameplay Hook Recipe",\n  "version": "1.0.0",\n  "lua_api": 4,\n  "changes": true,\n  "uses": ["ui", "server_commands"]\n}'},
            ],
        },
        {
            "id": "recipe_free_fly",
            "title": "Recipe: Free Fly & Ground-Snap Teleport",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "changes",
            "lua_api": 4,
            "uses": ["ui", "positions", "world", "server_commands"],
            "description": "Toggle Free Fly with configurable speed and teleport safely to the active map marker snapped cleanly to terrain height.",
            "path": "cookbook/free_fly_teleport",
            "files": [
                {"name": "main.lua", "lang": "lua", "code": """-- Free Fly & Map Marker Ground-Snap Teleport (Lua API 4+, Changes tier)
local p = bsx.ui.panel("Traversal Controls")

p:checkbox("Free Fly", game.movement.free_fly() or false, function(on)
    game.movement.set_free_fly(on)
end)
p:slider("Fly Speed", 5, 120, game.movement.fly_speed() or 25, function(v)
    game.movement.set_fly_speed(v)
end)
p:slider("Sprint / Move Scale", 0.5, 4.0, game.movement.speed() or 1.0, function(v)
    game.movement.set_speed(v)
end)
p:button("Teleport to Map Marker", function()
    local mk, err = game.world.map_marker()
    if not mk or not mk.active then
        bsx.ui.toast("Place a map waypoint first: " .. tostring(err), { level = "warn" })
        return
    end
    local ok, terr = game.world.teleport(mk.x, mk.y or 0, mk.z, 0, true)
    bsx.ui.toast(ok and "Teleported cleanly" or tostring(terr), { level = ok and "ok" or "fail" })
end)"""},
                {"name": "script.json", "lang": "json", "code": '{\n  "name": "Free Fly & Teleport",\n  "version": "1.0.0",\n  "lua_api": 4,\n  "changes": true,\n  "uses": ["ui", "positions", "world", "server_commands"]\n}'},
            ],
        },
        {
            "id": "recipe_world_explorer",
            "title": "Recipe: Quests, Skills & Mounts Inspector (API 7)",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "changes",
            "lua_api": 7,
            "uses": ["ui", "definitions", "snapshots", "server_commands"],
            "description": "Read active quests, inspect learned skill tables, toggle Dragon Summon Anywhere, and display structured results in a tabbed panel.",
            "path": "cookbook/world_explorer_api7",
            "files": [
                {"name": "main.lua", "lang": "lua", "code": """-- API 6-7 World & Definition Inspector
local p = bsx.ui.panel("World Systems (API 7)")

p:begin_tab_bar("sys_tabs")
if p:tab("Quests & Skills") then
    local qtext = p:text("Click refresh to read active quests")
    p:button("Refresh Active Quests", function()
        local list = game.quests.active() or {}
        p:set_text(qtext, string.format("Tracked active quests: %d", #list))
    end)
    p:end_tab()
end
if p:tab("Mounts") then
    p:checkbox("Allow Dragon Summon Anywhere", game.mounts.dragon_anywhere() or false, function(on)
        game.mounts.set_dragon_anywhere(on)
    end)
    p:checkbox("Lock Mount Display Stamina", game.mounts.display_stamina_lock() or false, function(on)
        game.mounts.set_display_stamina_lock(on)
    end)
    p:end_tab()
end
p:end_tab_bar()"""},
                {"name": "script.json", "lang": "json", "code": '{\n  "name": "API 7 World Explorer",\n  "version": "1.0.0",\n  "lua_api": 7,\n  "changes": true,\n  "uses": ["ui", "definitions", "snapshots", "server_commands"]\n}'},
            ],
        },
        {
            "id": "recipe_animated_hud",
            "title": "Recipe: Eased Overlay Bar (bsx.tween + bsx.draw)",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "safe",
            "lua_api": 4,
            "uses": ["ui"],
            "description": "Animate smooth progress bars and custom screen-space DX12 primitives cleanly on frame using bsx.tween.to and bsx.draw.rect.",
            "path": "cookbook/animated_hud_tween",
            "files": [
                {"name": "main.lua", "lang": "lua", "code": """-- Animated Eased HUD Meter (Safe tier, Lua API 4+)
local p = bsx.ui.panel("Tween Meter")
local progress = 0.0
local bar_id = p:progress(0.0, "Idle")

p:button("Animate Charge (1.2s)", function()
    bsx.tween.to(0.0, 1.0, 1.2, {
        ease = "out_cubic",
        on_update = function(val)
            progress = val
            p:set_value(bar_id, val)
            p:set_text(bar_id, string.format("%.0f%%", val * 100))
            bsx.draw.clear()
            bsx.draw.rect(30, 90, 220 * val, 10, "#D7263DFF", true)
        end,
        on_done = function()
            bsx.ui.toast("Charge complete!", { level = "ok" })
        end
    })
end)"""},
                {"name": "script.json", "lang": "json", "code": '{\n  "name": "Animated Tween Meter",\n  "version": "1.0.0",\n  "lua_api": 4,\n  "uses": ["ui"]\n}'},
            ],
        },
        {
            "id": "recipe_3d_actor_radar",
            "title": "Recipe: 3D Actor Radar (world_to_screen + bsx.draw)",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "safe",
            "lua_api": 4,
            "uses": ["snapshots", "positions", "ui"],
            "description": "Project nearby non-controlled actors onto the screen using game.actors(), game.camera.world_to_screen(), and bsx.draw.world_label() markers.",
            "path": "cookbook/actor_radar_3d",
            "files": [
                {"name": "main.lua", "lang": "lua", "code": """-- 3D World-Space Actor Radar (Safe tier, Lua API 4+)
local enabled = config.bool("Radar", "Enabled", true)
local max_actors = 12
local world_up = false

local panel = bsx.ui.panel("Actor Radar")
panel:checkbox("Draw 3D Actor Labels", enabled, function(v)
    enabled = (v == true)
    if not enabled then bsx.draw.clear() end
end)

bsx.on("world_ready", function() world_up = true end)
bsx.on("title_screen", function() world_up = false bsx.draw.clear() end)

bsx.on("frame", function()
    if not world_up or not enabled then return end
    bsx.draw.clear()
    local actors = game.actors(max_actors)
    if not actors then return end
    for _, a in ipairs(actors) do
        if not a.controlled and not a.dead and a.x and a.y and a.z then
            local sp = game.camera.world_to_screen(a.x, a.y + 1.8, a.z)
            if sp and sp.on_screen then
                local label = string.format("%s (%.0fm)", a.display_name or "Actor", a.distance or 0)
                bsx.draw.circle(sp.x, sp.y, 4, "#D7263DFF", true)
                bsx.draw.world_label(a.x, a.y + 2.0, a.z, label, "#FFFFFFE0", 1.0)
            end
        end
    end
end)"""},
                {"name": "script.json", "lang": "json", "code": '{\n  "name": "3D Actor Radar",\n  "version": "1.0.0",\n  "lua_api": 4,\n  "uses": ["snapshots", "positions", "ui"]\n}'},
            ],
        },
        {
            "id": "recipe_smart_sprint",
            "title": "Recipe: Out-of-Combat Sprint & Zero Stamina in Towns",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "changes",
            "lua_api": 5,
            "uses": ["player", "snapshots", "ui", "server_commands"],
            "description": "Use game.player_state() flags (in_town, in_battle) to apply a safe movement speed boost and zero stamina drain while exploring out of combat.",
            "path": "cookbook/smart_town_sprint",
            "files": [
                {"name": "main.lua", "lang": "lua", "code": """-- Contextual Town Explorer Boost (Lua API 5, Changes tier)
local enabled = true
local boost_active = false
local last_check = 0

local panel = bsx.ui.panel("Smart Town Sprint")
panel:checkbox("Enable Town Out-of-Combat Boost", enabled, function(v)
    enabled = (v == true)
    if not enabled and boost_active then
        game.movement.set_speed(1.0)
        game.gameplay.set_stamina_cost_scale(1.0)
        boost_active = false
    end
end)

bsx.on("frame", function()
    if not enabled then return end
    local now = os.clock()
    if now - last_check < 0.25 then return end
    last_check = now

    local ps = game.player_state()
    local want = (ps ~= nil) and (ps.in_town == true) and (not ps.in_battle)
    if want ~= boost_active then
        boost_active = want
        game.movement.set_speed(want and 1.35 or 1.0)
        game.gameplay.set_stamina_cost_scale(want and 0.0 or 1.0)
        bsx.ui.toast(want and "Town sprint active" or "Normal combat speed", { level = "info" })
    end
end)"""},
                {"name": "script.json", "lang": "json", "code": '{\n  "name": "Smart Town Sprint",\n  "version": "1.0.0",\n  "lua_api": 5,\n  "changes": true,\n  "uses": ["player", "snapshots", "ui", "server_commands"]\n}'},
            ],
        },
        {
            "id": "recipe_wardrobe_presets",
            "title": "Recipe: Part Visibility & Appearance Presets",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "changes",
            "lua_api": 6,
            "uses": ["ui", "player", "server_commands"],
            "description": "Hide or force-show equipment/costume parts by key and save/apply JSON appearance presets to data/ via bsx.fs.",
            "path": "cookbook/wardrobe_presets",
            "files": [
                {"name": "main.lua", "lang": "lua", "code": """-- Wardrobe & Part Visibility Presets (Lua API 6, Changes tier)
local p = bsx.ui.panel("Wardrobe Presets")
local parts, labels = {}, {}
local list_id

local function refresh_parts()
    parts = game.appearance.parts() or {}
    labels = {}
    for _, pt in ipairs(parts) do
        labels[#labels + 1] = string.format("%s (%d) mode=%d", pt.name or "Part", pt.key, pt.override_mode)
    end
    if list_id then p:set_items(list_id, labels, 1) end
end

list_id = p:listbox("Visible Parts", labels, { height = 180 }, function(idx)
    local pt = parts[idx]
    if pt then
        local next_mode = (pt.override_mode == 0) and -1 or 0
        game.appearance.set_part_visibility(pt.key, next_mode)
        refresh_parts()
    end
end)
p:button("Save Appearance Preset", function()
    local preset = game.appearance.export_preset()
    if preset then
        bsx.fs.write("preset_slot1.json", bsx.json.encode(preset, { pretty = true }))
        bsx.ui.toast("Saved preset_slot1.json", { level = "ok" })
    end
end)
p:same_line()
p:button("Clear Overrides", function()
    game.appearance.clear_part_overrides()
    refresh_parts()
end)"""},
                {"name": "script.json", "lang": "json", "code": '{\n  "name": "Wardrobe Presets",\n  "version": "1.0.0",\n  "lua_api": 6,\n  "changes": true,\n  "uses": ["ui", "player", "server_commands"]\n}'},
            ],
        },
        {
            "id": "recipe_weather_time_cycle",
            "title": "Recipe: Time-of-Day, Time Scale & Weather Controls",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "changes",
            "lua_api": 4,
            "uses": ["ui", "world", "server_commands"],
            "description": "Read the in-game clock and weather snapshot cleanly and bind Dawn/Noon/Dusk/Storm presets plus time-scale multipliers.",
            "path": "cookbook/weather_time_cycle",
            "files": [
                {"name": "main.lua", "lang": "lua", "code": """-- Time-of-Day & Weather Studio (Lua API 4+, Changes tier)
local p = bsx.ui.panel("Time & Weather")
local clock_id = p:text("Time: --:--")

p:button("Dawn 06:00", function() game.world.set_time(6, 0, 0, true) end)
p:same_line()
p:button("Noon 12:00", function() game.world.set_time(12, 0, 0, true) end)
p:same_line()
p:button("Midnight 00:00", function() game.world.set_time(0, 0, 0, true) end)
p:slider("Time Scale", 0.0, 10.0, 1.0, function(s) game.world.set_time_scale(s) end)
p:button("Heavy Storm", function()
    game.world.set_weather({ rain = 1.0, snow = 0.0, precipitation = 1.0, humidity = 0.95, cloudiness = 1.0, wind_speed = 24, fog = 0.52, cloud_density = 0.92, cloud_alpha = 1.0, sun_brightness = 0.36, wetness = 1.0 })
end)
p:same_line()
p:button("Snowfall", function()
    game.world.set_weather({ snow = 0.9, rain = 0.0, precipitation = 0.9, humidity = 0.85, cloudiness = 0.92, wind_speed = 11, fog = 0.40, cloud_density = 0.80, cloud_alpha = 0.92, sun_brightness = 0.55 })
end)
p:same_line()
p:button("Native Weather", function() game.world.reset_weather() end)

bsx.on("frame", function()
    local tm = game.time()
    if tm then p:set_text(clock_id, string.format("Day %d - %02d:%02d:%02d", tm.day, tm.hour, tm.minute, tm.second)) end
end)"""},
                {"name": "script.json", "lang": "json", "code": '{\n  "name": "Weather & Time Presets",\n  "version": "1.0.0",\n  "lua_api": 4,\n  "changes": true,\n  "uses": ["ui", "world", "server_commands"]\n}'},
            ],
        },
        {
            "id": "recipe_multi_file_modules",
            "title": "Recipe: Multi-File Modules & Sandboxed JSON Storage",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "safe",
            "lua_api": 4,
            "uses": ["ui"],
            "description": "Split larger Lua mods cleanly across helper modules with require('helpers.store') and manage JSON presets inside data/ via bsx.fs.",
            "path": "cookbook/multi_file_modules",
            "files": [
                {"name": "main.lua", "lang": "lua", "code": """-- Modular Multi-File Script Entrypoint (Safe tier, Lua API 4+)
local store = require("helpers.store")

local presets = store.load_or_default("presets/user.json", {
    accent = "#D7263D",
    scale = 1.0,
    favorites = {}
})

local p = bsx.ui.panel("Modular Pack")
p:text("Files under data/presets: " .. store.list_summary("presets"))
p:button("Save JSON Config", function()
    local ok, err = store.save_json("presets/user.json", presets)
    bsx.ui.toast(ok and "Saved data/presets/user.json" or tostring(err), { level = ok and "ok" or "fail" })
end)"""},
                {"name": "helpers/store.lua", "lang": "lua", "code": """-- helpers/store.lua: safe JSON + folder helper
local M = {}

function M.save_json(rel_path, tbl)
    local dir = rel_path:match("^(.+)/[^/]+$")
    if dir and not bsx.fs.exists(dir) then bsx.fs.mkdir(dir) end
    local encoded, err = bsx.json.encode(tbl, { pretty = true })
    if not encoded then return false, err end
    return pcall(bsx.fs.write, rel_path, encoded)
end

function M.load_or_default(rel_path, fallback)
    if not bsx.fs.exists(rel_path) then return fallback end
    local ok, raw = pcall(bsx.fs.read, rel_path)
    if not ok then return fallback end
    return bsx.json.decode(raw) or fallback
end

function M.list_summary(dir)
    if not bsx.fs.exists(dir) then return "(empty)" end
    return table.concat(bsx.fs.list(dir) or {}, ", ")
end

return M"""},
                {"name": "script.json", "lang": "json", "code": '{\n  "name": "Multi-File Module Template",\n  "version": "1.0.0",\n  "lua_api": 4,\n  "uses": ["ui"]\n}'},
            ],
        },
        {
            "id": "recipe_loot_pet_guard",
            "title": "Recipe: Event Stream Monitor (Loot, Quick-Slot & Zones)",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "safe",
            "lua_api": 7,
            "uses": ["ui", "player"],
            "description": "Subscribe to API 3-7 gameplay events (loot_pickup, quick_slot_use_after, zone_changed, weather_changed) and render a scrolling log in an ImGui panel.",
            "path": "cookbook/event_monitor",
            "files": [
                {"name": "main.lua", "lang": "lua", "code": """-- Live Event Stream Monitor (Safe tier, Lua API 7)
local p = bsx.ui.panel("Gameplay Event Log")
local ring = {}
local list_id

local function push_line(line)
    table.insert(ring, 1, line)
    if #ring > 24 then table.remove(ring) end
    if list_id then p:set_items(list_id, ring, 1) end
end

list_id = p:listbox("Recent Events", ring, { height = 220 })

bsx.on("loot_pickup", function(e)
    push_line(string.format("[LOOT] kind=%s target=%d result=%d", e.kind, e.target_key, e.result))
end)
bsx.on("quick_slot_use_after", function(e)
    push_line(string.format("[SLOT] idx=%d amount=%d result=%d", e.index, e.amount, e.result))
end)
bsx.on("zone_changed", function(e)
    push_line(string.format("[ZONE] safe=%s town=%s", tostring(e.in_safe_zone), tostring(e.in_town)))
end)
bsx.on("weather_changed", function(e)
    push_line(string.format("[WEATHER] mask=0x%X precip=%.2f", e.weather_mask, e.precipitation))
end)"""},
                {"name": "script.json", "lang": "json", "code": '{\n  "name": "Event Stream Monitor",\n  "version": "1.0.0",\n  "lua_api": 7,\n  "uses": ["ui", "player"]\n}'},
            ],
        },
        {
            "id": "recipe_cpp_asi_hooks",
            "title": "Recipe: Complete C++23 ASI Mod (FunctionHook)",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "native_cpp",
            "tier": "native_sdk",
            "lua_api": 0,
            "uses": ["cdal.lib"],
            "description": "C++23 ASI boilerplate following every CDAL rule: process guard, worker thread init, cdal::Feature lookup, and shared FunctionHook<Fn>.",
            "path": "cookbook/cpp_asi_template",
            "files": [
                {"name": "plugin.cpp", "lang": "cpp", "code": """#define CDAL_SHARED
#include <cdal/cdal.hpp>
#include <cdal/hooks.hpp>
#include <cdal/ids.hpp>
#include <windows.h>

using UpdateFn = void (*)(void*);
static cdal::hooks::FunctionHook<UpdateFn> g_update_hook;
static cdal::Feature g_feat{"My Mod", "Core Tick"};

static void hk_update(void* self) {
    g_update_hook.original()(self);
}

static bool in_game_process() {
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    return wcsstr(path, L"CrimsonDesert.exe") != nullptr;
}

static DWORD WINAPI worker(LPVOID) {
    if (!cdal::init()) {
        OutputDebugStringA(cdal::last_error().c_str());
        return 0;
    }
    std::string missing, err;
    if (!g_feat.require({cdal::ids::Game::Update}, &missing)) {
        g_feat.off("Missing IDs on build " + cdal::build() + ": " + missing);
        return 0;
    }
    if (!g_update_hook.install(cdal::ids::Game::Update, &hk_update, {"My Mod", 0}, &err)) {
        g_feat.off(err);
    }
    return 0;
}

BOOL APIENTRY DllMain(HMODULE mod, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH && in_game_process()) {
        DisableThreadLibraryCalls(mod);
        if (HANDLE t = CreateThread(nullptr, 0, worker, nullptr, 0, nullptr)) CloseHandle(t);
    }
    return TRUE;
}"""},
            ],
        },
        {
            "id": "recipe_cpp_midhook",
            "title": "Recipe: C++23 Register MidHook (cdal_context)",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "native_cpp",
            "tier": "native_sdk",
            "lua_api": 0,
            "uses": ["cdal.lib"],
            "description": "Install a conflict-free MidHook via cdal::hooks::MidHook::create to inspect or adjust registers safely at a CDAL code ID (e.g., ItemDurability::ApplyDelta_Hook).",
            "path": "cookbook/cpp_midhook",
            "files": [
                {"name": "midhook.cpp", "lang": "cpp", "code": """#define CDAL_SHARED
#include <cdal/cdal.hpp>
#include <cdal/hooks.hpp>
#include <cdal/ids.hpp>
#include <cstdint>

static cdal::hooks::MidHook g_no_wear;
static cdal::Feature g_no_wear_feat{"My Mod", "No durability wear"};

void install_no_wear() {
    std::string missing, err;
    if (!g_no_wear_feat.require({cdal::ids::ItemDurability::ApplyDelta_Hook}, &missing)) {
        return;
    }
    g_no_wear = cdal::hooks::MidHook::create(
        cdal::ids::ItemDurability::ApplyDelta_Hook,
        [](cdal_context& ctx) {
            if (static_cast<std::int16_t>(ctx.r12) < 0) ctx.r12 = 0; // r12w = signed delta
        },
        {"My Mod", 0}, &err);
    if (!g_no_wear) g_no_wear_feat.off(err);
}"""},
            ],
        },
        {
            "id": "recipe_perf_hud",
            "title": "Recipe: Live FPS, 1% Low & RAM Performance Overlay",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "safe",
            "lua_api": 7,
            "uses": [],
            "description": "Resolution-aware FPS, 1% low, frame time, and RAM corner HUD built with bsx.every, bsx.system.info, bsx.memory.info, bsx.draw, Ctrl+F9 toggle, and clipboard benchmark export.",
            "path": "bsx/lua/cookbook/perf_hud",
            "files": ph_files,
        },
        {
            "id": "recipe_dps_meter",
            "title": "Recipe: Floating Combat Text, Enemy Nameplates & DPS Meter",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "safe",
            "lua_api": 8,
            "uses": ["ui", "player", "snapshots", "positions", "inventory", "definitions"],
            "description": "Safe-tier Floating Combat Text and clean customizable 3D Enemy Nameplates with Combat / Aggro Only default filtering, non-hostile wildlife, prop/chest, and editable manual exclusions (defaulting to Shadow Harpy), internal buff filtering, debounced INI saves, automatic World Map / menu / cutscene suppression (game.ui.state), 6 visual styles, 6 complete themes, full color pickers, dynamic Low-HP gradients, non-target fade, multi-state Live Preview, debuff pills, and DPS diagnostics.",
            "path": "bsx/lua/cookbook/dps_meter",
            "files": dps_files,
        },
        {
            "id": "recipe_load_profiler",
            "title": "Recipe: FastLoad-Style Load-Time Profiler & History CSV",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "safe",
            "lua_api": 7,
            "uses": ["ui"],
            "description": "FastLoad-inspired Safe-tier telemetry mod measuring startup, fast-travel, and save-reload durations (load_request -> world_ready), tracking working-set RAM MB, logging to data/load_history.csv, showing avg/best/worst stats in F10, and copying a benchmark summary.",
            "path": "bsx/lua/cookbook/load_profiler",
            "files": lp_files,
        },
        {
            "id": "recipe_fastload_qol",
            "title": "Recipe: FastLoad Companion QoL (Loading Music, Instant Hold & Quick-Freeze)",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "changes",
            "lua_api": 7,
            "uses": ["ui", "world", "positions"],
            "description": "FastLoad companion mod adding chunked procedural data/loading.wav loading-screen audio, configurable instant hold-to-interact & menu time scale, and a Ctrl+Shift+P Quick-Freeze (0.05x) + RAM Trim hotkey with an on-screen pause banner.",
            "path": "bsx/lua/cookbook/fastload_qol",
            "files": flq_files,
        },
        {
            "id": "recipe_spellcraft_enchants",
            "title": "Recipe: Weapon Enchants & VFX Studio (Experimental Test)",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "changes",
            "lua_api": 8,
            "uses": ["ui", "player", "snapshots", "positions", "definitions", "world", "combat", "server_commands"],
            "description": "Experimental Test (multiple behaviors do not work as intended yet, though promising): Multi-layer Weapon VFX Enchantments (Lightning default + custom .effect layers, socket/offset/scale/state machine + 3D blade gizmo + on-hit/on-kill VFX, bonus/splash damage, buffs, knockback, groggy, hitstop).",
            "path": "bsx/lua/cookbook/spellcraft_enchants",
            "files": sc_files,
        },
        {
            "id": "recipe_fast_travel_bookmarks",
            "title": "Recipe: Custom Teleport Bookmarks & Shareable Waypoints",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "changes",
            "lua_api": 7,
            "uses": ["ui", "player", "snapshots", "positions", "server_commands"],
            "description": "Save named locations to sandboxed JSON, filter them in an ImGui listbox, warp cleanly with terrain snap, and share/copy bookmark JSON via clipboard.",
            "path": "bsx/lua/cookbook/fast_travel_bookmarks",
            "files": ft_files,
        },
        {
            "id": "recipe_cinematic_photo_rig",
            "title": "Recipe: Cinematic Letterbox & A->B Camera Dolly",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "changes",
            "lua_api": 7,
            "uses": ["ui", "player", "server_commands"],
            "description": "Resolution-aware cinema letterbox bars (Auto, 2.39:1, 2.76:1, 3.20:1, Custom %) + rule-of-thirds overlay using bsx.draw.viewport()/bsx.system.info(), plus eased A->B Free-Cam dolly tracks via bsx.tween.",
            "path": "cookbook/cinematic_photo_rig",
            "files": [
                {"name": "main.lua", "lang": "lua", "code": """-- Cinematic Letterbox & Smooth A->B Camera Dolly (Changes tier, Lua API 7+)
local p = bsx.ui.panel("Cinema Rig")
local letterbox = false
local thirds = false
local freeze_world = false
local duration = 4.0
local aspect_mode = 1
local bar_pct = 12.0
local key_a, key_b, dolly_handle = nil, nil, nil
local last_w, last_h, poll_tick = 0, 0, 0
local warned_ultrawide = false

local ASPECT_LABELS = {
    "Auto Cinema (2.39:1 / Bar % on 21:9)",
    "2.39:1 Scope (exact)",
    "2.76:1 Ultra Panavision",
    "3.20:1 Super Ultrawide",
    "Custom Bar Height (%)",
}
local ASPECT_RATIOS = { 2.39, 2.39, 2.76, 3.20, 0 }

local function get_viewport()
    if bsx.draw and bsx.draw.viewport then
        local ok, vp = pcall(bsx.draw.viewport)
        if ok and type(vp) == "table" and (tonumber(vp.w) or 0) > 0 and (tonumber(vp.h) or 0) > 0 then
            return tonumber(vp.w), tonumber(vp.h)
        end
    end
    local sys = bsx.system and bsx.system.info and bsx.system.info() or nil
    if sys and (tonumber(sys.viewport_w) or 0) > 0 and (tonumber(sys.viewport_h) or 0) > 0 then
        return tonumber(sys.viewport_w), tonumber(sys.viewport_h)
    end
    return 1920, 1080
end

local info_lbl = p:text("Viewport: -- | Bars: off")

local function redraw_guides()
    bsx.draw.clear()
    local w, h = get_viewport()
    last_w, last_h = w, h
    local bar_h = 0
    if letterbox then
        if aspect_mode == 5 then
            bar_h = math.max(2, math.floor(h * (bar_pct / 100.0) + 0.5))
        else
            local ratio = ASPECT_RATIOS[aspect_mode] or 2.39
            bar_h = math.max(0, math.floor((h - (w / ratio)) * 0.5 + 0.5))
            if aspect_mode == 1 and bar_h < 16 then
                bar_h = math.max(2, math.floor(h * (bar_pct / 100.0) + 0.5))
            elseif aspect_mode == 2 and bar_h < 2 then
                if not warned_ultrawide then
                    warned_ultrawide = true
                    bsx.ui.toast("Screen is already 2.39:1+ ultrawide; pick 2.76:1 or Auto/Custom", { level = "warn" })
                end
            end
        end
        if bar_h > 0 then
            bsx.draw.rect(0, 0, w, bar_h, "#000000FF", true)
            bsx.draw.rect(0, h - bar_h, w, bar_h, "#000000FF", true)
        end
    end
    if thirds then
        for i = 1, 2 do
            bsx.draw.line(w * i / 3, 0, w * i / 3, h, "#FFFFFF55", 1)
            bsx.draw.line(0, h * i / 3, w, h * i / 3, "#FFFFFF55", 1)
        end
    end
    local asp = (h > 0) and (w / h) or 1.78
    p:set_text(info_lbl, string.format("Viewport: %dx%d (%.2f:1) | Bars: %s",
        math.floor(w), math.floor(h), asp,
        letterbox and (bar_h > 0 and (tostring(bar_h) .. "px") or "0px (screen wider than ratio)") or "off"))
end

local function capture_point(label)
    if not game.camera.free_cam() then game.camera.set_free_cam(true) end
    local pose = game.camera.pose()
    if not pose or not pose.valid then return nil end
    bsx.ui.toast("Captured keyframe " .. label, { level = "ok" })
    return { x = pose.x, y = pose.y, z = pose.z, fov = game.camera.fov() or 60 }
end

p:text("Free Cam controls: Arrows + PgUp/PgDn (or WASD + E/Q), Shift fast, Alt fine (player frozen)")
p:checkbox("Cinema Letterbox", letterbox, function(v)
    letterbox = (v == true)
    warned_ultrawide = false
    redraw_guides()
end)
p:same_line()
p:checkbox("Rule of Thirds Grid", thirds, function(v) thirds = (v == true); redraw_guides() end)
p:combo("Letterbox Mode", ASPECT_LABELS, aspect_mode, function(idx)
    aspect_mode = idx
    warned_ultrawide = false
    if letterbox then redraw_guides() end
end)
p:slider("Bar Height (%)", 2.0, 30.0, bar_pct, function(v)
    bar_pct = v
    if letterbox and (aspect_mode == 1 or aspect_mode == 5) then redraw_guides() end
end)
local freeze_cb = p:checkbox("Freeze World (0.05x)", freeze_world, function(v)
    freeze_world = (v == true)
    if game.world and game.world.set_game_speed then
        pcall(game.world.set_game_speed, freeze_world and 0.05 or nil)
    end
end)
p:slider("Dolly Duration (s)", 1.0, 15.0, duration, function(v) duration = v end)
p:button("Set Start (A)", function() key_a = capture_point("A") end)
p:same_line()
p:button("Set End (B)", function() key_b = capture_point("B") end)
p:button("Play Smooth Dolly A -> B", function()
    if not (key_a and key_b) then bsx.ui.toast("Set both A and B keyframes first", { level = "warn" }); return end
    if dolly_handle then dolly_handle:off() end
    game.camera.set_free_cam(true)
    dolly_handle = bsx.tween.to(key_a, key_b, duration, {
        ease = "in_out_cubic",
        on_update = function(v)
            game.camera.set_free_cam_pos(v.x, v.y, v.z)
            game.camera.set_fov(v.fov)
        end,
        on_done = function() bsx.ui.toast("Dolly shot complete!", { level = "ok" }) end,
    })
end)
p:same_line()
p:button("Reset All", function()
    if dolly_handle then dolly_handle:off(); dolly_handle = nil end
    freeze_world = false
    p:set_value(freeze_cb, false)
    if game.camera then
        pcall(game.camera.set_free_cam, false)
        pcall(game.camera.set_fov, nil)
        pcall(game.camera.set_roll, 0.0)
        if game.camera.set_dof then pcall(game.camera.set_dof, nil) end
    end
    if game.world and game.world.set_game_speed then pcall(game.world.set_game_speed, nil) end
    bsx.ui.toast("Camera Rig reset to native defaults", { level = "info" })
end)

bsx.on("frame", function()
    if not (letterbox or thirds) then return end
    poll_tick = poll_tick + 1
    if poll_tick < 30 then return end
    poll_tick = 0
    local w, h = get_viewport()
    if w ~= last_w or h ~= last_h then redraw_guides() end
end)

function on_unload()
    if dolly_handle then dolly_handle:off(); dolly_handle = nil end
    bsx.draw.clear()
end"""},
                {"name": "script.json", "lang": "json", "code": '{\n  "name": "Cinematic Photo Rig",\n  "version": "1.0.0",\n  "lua_api": 7,\n  "changes": true,\n  "uses": ["ui", "player", "server_commands"]\n}'},
            ],
        },
        {
            "id": "recipe_dynamic_immersion_hud",
            "title": "Recipe: Contextual FOV & Town Immersion Comfort",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "changes",
            "lua_api": 7,
            "uses": ["ui", "player", "server_commands"],
            "description": "Widens FOV during combat, eases back during exploration, and removes sprint stamina cost inside safe zones and towns.",
            "path": "cookbook/dynamic_immersion",
            "files": [
                {"name": "main.lua", "lang": "lua", "code": """-- Contextual FOV + Town Comfort (Changes tier, Lua API 7+)
local explore_fov, combat_fov = 68.0, 80.0
local fov_tween, town_stam_hook = nil, nil
local active, in_combat, in_town = true, false, false

local function tween_fov(target)
    if not active then return end
    if fov_tween then fov_tween:off(); fov_tween = nil end
    local cur = game.camera.fov() or explore_fov
    fov_tween = bsx.tween.to(cur, target, 0.55, {
        ease = "out_cubic",
        on_update = function(v)
            if active and game.camera and game.camera.set_fov then game.camera.set_fov(v) end
        end,
    })
end

local function reset_fov_default()
    if fov_tween then fov_tween:off(); fov_tween = nil end
    if game.camera and game.camera.set_fov then
        pcall(game.camera.set_fov, nil)
    end
end

local function update_town_stamina(town_flag)
    in_town = town_flag == true
    if not active then
        if town_stam_hook then town_stam_hook:enable(false) end
        return
    end
    if town_stam_hook then town_stam_hook:enable(in_town) end
end

bsx.on("world_ready", function()
    if not town_stam_hook then
        town_stam_hook = game.hooks.add("on_stamina_cost", { mult = 0.0, add = 0.0, priority = 10, enabled = false })
    end
    local st = game.player_state()
    if st then update_town_stamina(st.in_town or st.in_safe_zone) end
end)

bsx.on("zone_changed", function(e)
    update_town_stamina(e.in_town or e.in_safe_zone)
end)

bsx.on("battle_state", function(e)
    if e.in_battle ~= in_combat then
        in_combat = e.in_battle == true
        if active then tween_fov(in_combat and combat_fov or explore_fov) end
    end
end)

function on_unload()
    active = false
    reset_fov_default()
    if town_stam_hook then
        pcall(function() town_stam_hook:enable(false) end)
        pcall(function() town_stam_hook:remove() end)
        town_stam_hook = nil
    end
end

local p = bsx.ui.panel("Dynamic Immersion")
p:checkbox("Enable Dynamic Immersion", active, function(v)
    active = (v == true)
    if not active then
        if town_stam_hook then town_stam_hook:enable(false) end
        reset_fov_default()
    else
        if town_stam_hook then town_stam_hook:enable(in_town) end
        tween_fov(in_combat and combat_fov or explore_fov)
    end
end)
p:same_line()
p:button("Reset FOV to Default", reset_fov_default)
p:slider("Explore FOV", 50, 100, explore_fov, function(v) explore_fov = v; if active and not in_combat then tween_fov(v) end end)
p:slider("Combat FOV", 55, 115, combat_fov, function(v) combat_fov = v; if active and in_combat then tween_fov(v) end end)"""},
                {"name": "script.json", "lang": "json", "code": '{\n  "name": "Dynamic Immersion",\n  "version": "1.0.0",\n  "lua_api": 7,\n  "changes": true,\n  "uses": ["ui", "player", "server_commands"]\n}'},
            ],
        },
        {
            "id": "recipe_auto_potion_lifesaver",
            "title": "Recipe: Auto-Eat Food Picker & Low-HP Lifesaver",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "changes",
            "lua_api": 7,
            "uses": ["ui", "player", "inventory", "definitions", "snapshots", "server_commands"],
            "description": "Searchable bag food/consumable picker with stack counts, observed HP healed tracking, test-eat button, auto-fallback to next food, crimson low-HP vignette, auto-eat below threshold, and debounced INI saves.",
            "path": "bsx/lua/cookbook/auto_potion_lifesaver",
            "files": ap_files,
        },
        {
            "id": "recipe_godmode_sandbox",
            "title": "Recipe: God Mode & Sandbox (No Stamina Drain, Free Fly, Cheats)",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "changes",
            "lua_api": 8,
            "uses": ["ui", "player", "snapshots", "server_commands"],
            "description": "Clean single-panel trainer for God Mode (zero damage taken), Infinite Stamina/MP, No Fall Damage, Unbreakable Gear, Infinite Ammo/Consumables, Free Fly (with F7 hotkey), Stealth, and Economy/XP multipliers.",
            "path": "bsx/lua/cookbook/godmode_sandbox",
            "files": gm_files,
        },
        {
            "id": "recipe_loot_value_tracker",
            "title": "Recipe: Inventory-Diff Loot Feed & Screen Ticker",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "safe",
            "lua_api": 7,
            "uses": ["ui", "player", "inventory", "definitions"],
            "description": "Detects newly gained bag items every 500 ms via game.inventory.list() snapshot diffs with localized item names (game.item_display_name), bottom-left fading on-screen loot ticker, drops/hour pace, and clipboard log copy.",
            "path": "cookbook/loot_tracker",
            "files": [
                {"name": "main.lua", "lang": "lua", "code": r"""-- Session Loot Tracker (Inventory-Diff + Localized Names + Screen Ticker, Safe tier, Lua API 7+)
local p = bsx.ui.panel("Loot Tracker")
if p.set_theme then
    pcall(p.set_theme, p, {
        accent = "#10B981",
        header = "#142620",
        child_bg = "#101615",
        border = "#065F46"
    })
end

local show_ticker = config.bool("Loot", "ScreenTicker", true)
local toast_loot = config.bool("Loot", "ToastOnDrop", false)

local function save_cfg()
    config.set("Loot", "ScreenTicker", show_ticker)
    config.set("Loot", "ToastOnDrop", toast_loot)
    config.save()
end

local started = os.clock()
local session_items, session_events, unique_count = 0, 0, 0
local baseline_ready, last_actor_key = false, nil
local baseline = {}
local per_item_totals = {}
local name_cache = {}
local feed = {}
local ticker = {}
local had_drawn = false

local stat_lbl = p:text("Items: 0  |  Drops: 0  |  Rate: 0.0 / hr  |  Unique: 0")
local cb_ticker = p:checkbox("On-Screen Loot Ticker", show_ticker, function(v)
    show_ticker = v
    if not v and had_drawn and bsx.draw and bsx.draw.clear then
        pcall(bsx.draw.clear)
        ticker = {}
        had_drawn = false
    end
    save_cfg()
end)
p:same_line()
local cb_toast = p:checkbox("Corner Toast on Loot", toast_loot, function(v)
    toast_loot = v
    save_cfg()
end)
local list_id = p:listbox("Recent Looted Items", { "(watching inventory changes)" }, { height = 240 })

local function item_label(row)
    if name_cache[row] then return name_cache[row] end
    local lbl
    if game.item_display_name then
        local ok, dn = pcall(game.item_display_name, row)
        if ok and type(dn) == "string" and #dn > 0 then lbl = dn end
    end
    if not lbl and game.item_name then
        local ok, nm = pcall(game.item_name, row)
        if ok and type(nm) == "string" and #nm > 0 then lbl = nm end
    end
    if not lbl then lbl = "Item #" .. tostring(row) end
    if #lbl > 48 then lbl = lbl:sub(1, 45) .. "..." end
    name_cache[row] = lbl
    return lbl
end

local function fmt_elapsed(sec)
    local m = math.floor(sec / 60)
    local s = math.floor(sec % 60)
    return string.format("%02d:%02d", m, s)
end

local function sync()
    local hrs = math.max(1 / 3600, (os.clock() - started) / 3600.0)
    local txt = string.format("Items: %d  |  Drops: %d  |  Rate: %.1f / hr  |  Unique: %d",
        session_items, session_events, session_items / hrs, unique_count)
    p:set_text(stat_lbl, txt:sub(1, 125))
end

local function push_drop(row, delta, bag_total, label_override)
    local lbl = label_override or item_label(row)
    local now = os.clock()
    if row and not per_item_totals[row] then unique_count = unique_count + 1 end
    if row then per_item_totals[row] = (per_item_totals[row] or 0) + delta end
    session_items = session_items + delta
    session_events = session_events + 1

    local line = bag_total
        and string.format("[%s] +%d %s (Bag: %d)", fmt_elapsed(now - started), delta, lbl, bag_total)
        or string.format("[%s] +%d %s", fmt_elapsed(now - started), delta, lbl)
    table.insert(feed, 1, line)
    if #feed > 80 then table.remove(feed) end
    p:set_items(list_id, feed, 1)

    if show_ticker then
        table.insert(ticker, 1, { text = string.format("+%d %s", delta, lbl), born = now, dur = 4.2 })
        if #ticker > 6 then table.remove(ticker) end
    end
    if toast_loot then
        bsx.ui.toast(string.format("Loot: +%d %s", delta, lbl), { level = "ok", duration_ms = 2400 })
    end
    sync()
end

local function reset_baseline()
    baseline_ready = false
    baseline = {}
end

local function poll_inventory()
    if not (game.inventory and game.inventory.list) then return end
    local ok, inv = pcall(game.inventory.list, 2048)
    if not ok or type(inv) ~= "table" then return end

    local totals = {}
    for i = 1, #inv do
        local it = inv[i]
        if it and it.row then
            local cnt = tonumber(it.count) or 1
            if cnt > 0 then
                totals[it.row] = (totals[it.row] or 0) + cnt
            end
        end
    end

    if not baseline_ready or (inv.actor_key and last_actor_key and inv.actor_key ~= last_actor_key) then
        baseline = totals
        last_actor_key = inv.actor_key
        baseline_ready = true
        return
    end
    last_actor_key = inv.actor_key or last_actor_key

    local gained = {}
    for row, cnt in pairs(totals) do
        local prev = baseline[row] or 0
        if cnt > prev then
            gained[#gained + 1] = { row = row, delta = cnt - prev, total = cnt }
        end
    end
    table.sort(gained, function(a, b) return a.row < b.row end)
    for i = 1, #gained do
        push_drop(gained[i].row, gained[i].delta, gained[i].total)
    end
    baseline = totals
end

bsx.every(500, function()
    poll_inventory()
    sync()
end)

bsx.on("loot_pickup", function(e)
    if e and e.target_key and e.target_key > 0 then
        bsx.log(string.format("loot_pickup: kind=%s target=%d res=%d",
            tostring(e.kind), e.target_key or 0, e.result or 0))
    end
end)

bsx.on("world_ready", reset_baseline)
bsx.on("save_loaded", reset_baseline)
bsx.on("load_request", reset_baseline)
bsx.on("title_screen", reset_baseline)

bsx.on("frame", function()
    if #ticker == 0 then
        if had_drawn and bsx.draw and bsx.draw.clear then
            bsx.draw.clear()
            had_drawn = false
        end
        return
    end
    if not (show_ticker and bsx.draw and bsx.draw.clear) then return end
    bsx.draw.clear()
    local si = bsx.system and bsx.system.info and bsx.system.info() or nil
    local vh = (si and si.viewport_h and si.viewport_h > 0) and si.viewport_h or 1080
    local now = os.clock()
    local alive = {}
    local y = vh - 210
    for i = 1, #ticker do
        local tk = ticker[i]
        local p01 = (now - tk.born) / tk.dur
        if p01 < 1.0 then
            alive[#alive + 1] = tk
            local a = (p01 < 0.08) and (p01 / 0.08) or ((p01 > 0.72) and (1.0 - (p01 - 0.72) / 0.28) or 1.0)
            local aa = math.max(0, math.min(255, math.floor(a * 255 + 0.5)))
            bsx.draw.text(28, y + 1, tk.text, string.format("#000000%02X", math.floor(aa * 0.85)), 1.05)
            bsx.draw.text(27, y, tk.text, string.format("#34D399%02X", aa), 1.05)
            y = y - 24
        end
    end
    ticker = alive
    had_drawn = (#ticker > 0)
end)

p:button("Test Ticker", function()
    push_drop(nil, 3, nil, "Sample Crimson Ore")
end)
p:same_line()
p:button("Reset Session", function()
    started = os.clock()
    session_items, session_events, unique_count = 0, 0, 0
    per_item_totals = {}
    feed = {}
    ticker = {}
    if had_drawn and bsx.draw and bsx.draw.clear then pcall(bsx.draw.clear); had_drawn = false end
    reset_baseline()
    p:set_items(list_id, { "(session reset - watching inventory)" }, 1)
    sync()
end)
p:same_line()
p:button("Copy Loot Log", function()
    local ok = bsx.system.copy_text(#feed > 0 and table.concat(feed, "\n") or "No loot recorded yet.")
    bsx.ui.toast(ok and "Loot log copied!" or "Nothing to copy", { level = ok and "ok" or "warn" })
end)

function on_unload()
    if bsx.draw and bsx.draw.clear then pcall(bsx.draw.clear) end
end"""},
                {"name": "script.json", "lang": "json", "code": "{\n  \"name\": \"Loot Tracker\",\n  \"version\": \"1.1.0\",\n  \"lua_api\": 7,\n  \"uses\": [\"ui\", \"player\", \"inventory\", \"definitions\"],\n  \"needs_ids\": [\n    \"ItemInfo::DisplayName\",\n    \"Localization::sTextPoolManager\"\n  ]\n}"},
            ],
        },
        {
            "id": "recipe_boss_rush_practice",
            "title": "Recipe: Boss Rush & Parry Practice Arena Trainer",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "changes",
            "lua_api": 7,
            "uses": ["ui", "world", "server_commands"],
            "description": "Tune parry window & parry range sliders live, toggle zero-damage sparring mode with an on_damage hook, bind a 0.5x slow-mo hotkey, and count Boss Rush phases.",
            "path": "cookbook/boss_practice_trainer",
            "files": [
                {"name": "main.lua", "lang": "lua", "code": """-- Boss Rush & Parry Practice Trainer (Changes tier, Lua API 7+)
local p = bsx.ui.panel("Parry & Boss Practice")
local god_hook = game.hooks.add("on_damage", { target = "taken", mult = 0.0, add = 0.0, priority = 50, enabled = false })
local slowmo = false
local rush_lbl = p:text("Boss Rush: idle")

p:checkbox("No Damage Taken (Sparring Mode)", false, function(on)
    if god_hook then god_hook:enable(on) end
end)
p:slider("Parry Window Scale", 0.5, 4.0, game.gameplay.parry_window_scale() or 1.0, function(v)
    game.gameplay.set_parry_window_scale(v)
end)
p:slider("Parry Range Scale", 0.5, 3.0, game.gameplay.parry_range_scale() or 1.0, function(v)
    game.gameplay.set_parry_range_scale(v)
end)

local function toggle_slowmo()
    slowmo = not slowmo
    game.world.set_game_speed(slowmo and 0.5 or 1.0)
    bsx.ui.toast(slowmo and "Practice Slow-Mo 0.5x" or "Normal Speed 1.0x", { level = "info" })
end
p:button("Toggle Slow-Mo (Ctrl+F11)", toggle_slowmo)
pcall(bsx.hotkey, "ctrl+f11", toggle_slowmo)

bsx.on("boss_rush_event", function(e)
    p:set_text(rush_lbl, string.format("Boss Rush: %s | %s (%d/%d)", e.phase, e.event_name, e.round, e.round_limit))
end)"""},
                {"name": "script.json", "lang": "json", "code": '{\n  "name": "Parry & Boss Practice",\n  "version": "1.0.0",\n  "lua_api": 7,\n  "changes": true,\n  "uses": ["ui", "world", "server_commands"]\n}'},
            ],
        },
        {
            "id": "recipe_fishing_gathering_qol",
            "title": "Recipe: Cozy Fishing, Gathering & Dragon Mount QoL",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "changes",
            "lua_api": 7,
            "uses": ["ui", "server_commands"],
            "description": "All-in-one life-skill control panel: fish/bug catch multipliers, trap chance scale, instant interaction hold bypass, Dragon Anywhere summon, and mount stamina lock.",
            "path": "bsx/lua/cookbook/fishing_gathering_qol",
            "files": fg_files,
        },
        {
            "id": "recipe_shareable_wardrobe",
            "title": "Recipe: Shareable Outfit Studio (Clipboard Export/Import)",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "lua",
            "tier": "changes",
            "lua_api": 7,
            "uses": ["ui", "server_commands"],
            "description": "Export your character part visibility preset to JSON, copy it straight to Discord with bsx.system.copy_text, or paste & apply a friend's preset code live.",
            "path": "cookbook/shareable_wardrobe",
            "files": [
                {"name": "main.lua", "lang": "lua", "code": """-- Shareable Outfit Studio (Changes tier, Lua API 7+)
local p = bsx.ui.panel("Shareable Wardrobe")
local paste_buf = ""
local box_id = nil

p:button("Export Current Look to Clipboard", function()
    local preset, err = game.appearance.export_preset()
    if not preset then bsx.ui.toast(tostring(err), { level = "warn" }); return end
    local encoded = bsx.json.encode(preset)
    paste_buf = encoded
    if box_id then p:set_value(box_id, encoded) end
    bsx.system.copy_text(encoded)
    bsx.ui.toast("Look preset copied to clipboard!", { level = "ok" })
end)

box_id = p:multiline("Paste Preset JSON", paste_buf, 110, function(v) paste_buf = v or "" end)

p:button("Apply Pasted Look", function()
    local ok_j, preset = pcall(bsx.json.decode, paste_buf)
    if not ok_j or type(preset) ~= "table" then
        bsx.ui.toast("Invalid preset JSON", { level = "warn" }); return
    end
    local ok, err = game.appearance.apply_preset(preset)
    bsx.ui.toast(ok and "Applied shared preset!" or tostring(err), { level = ok and "ok" or "warn" })
end)
p:same_line()
p:button("Reset Parts", function()
    game.appearance.clear_part_overrides()
    bsx.ui.toast("Appearance part overrides cleared", { level = "info" })
end)"""},
                {"name": "script.json", "lang": "json", "code": '{\n  "name": "Shareable Wardrobe",\n  "version": "1.0.0",\n  "lua_api": 7,\n  "changes": true,\n  "uses": ["ui", "server_commands"]\n}'},
            ],
        },
        {
            "id": "recipe_cozy_explorer_pack",
            "title": "Recipe: Data-Only Cozy Explorer Pack (tweaks.json v4)",
            "category": "Cookbook Recipes",
            "featured": True,
            "kind": "data_only",
            "tier": "data_only",
            "lua_api": 7,
            "uses": ["server_commands"],
            "description": "Data-only Lua API 7 pack using tweaks.json schema_version 4 to enable Dragon Anywhere, lock mount stamina, boost fishing/gathering, widen parry range, and cut crafting materials in half.",
            "path": "cookbook/cozy_explorer_pack",
            "files": [
                {"name": "tweaks.json", "lang": "json", "code": """{
  "schema_version": 4,
  "description": "Cozy Explorer preset: mounts, fishing, forgiving parries & lighter crafting.",
  "recipes": {
    "1": {
      "name": "Half-Cost Starter Craft",
      "material_count_scale": 0.5
    }
  },
  "gameplay": {
    "dragon_anywhere": true,
    "mount_display_stamina_lock": true,
    "fish_catch_multiplier": 3,
    "bug_catch_multiplier": 3,
    "gather_multiplier": 2,
    "parry_range_scale": 1.35,
    "ignore_wanted_surcharge": true,
    "stamina_cost_scale": 0.7
  },
  "hooks": [
    {
      "channel": "on_parry_window",
      "mult": 1.25,
      "add": 0.0,
      "priority": 0,
      "enabled": true
    }
  ]
}"""},
                {"name": "script.json", "lang": "json", "code": '{\n  "name": "Cozy Explorer Pack",\n  "version": "1.0.0",\n  "lua_api": 7,\n  "data_only": true,\n  "changes": true,\n  "uses": ["server_commands"]\n}'},
            ],
        },
    ]


def classify_example_domain(eid: str, is_data: bool, kind: str) -> str:
    if kind == "native_cpp":
        return "Native C / C++"
    if is_data:
        return "Data-Only Packs"
    k = eid.lower()
    if any(w in k for w in ("hud_", "panel", "multi_file", "player_toolkit", "menu_", "key_echo")):
        return "UI & Overlays"
    if any(w in k for w in ("appearance", "outfit", "wardrobe", "horse_display")):
        return "Appearance & Outfits"
    if any(w in k for w in ("photo", "camera", "aerial", "flight", "motion", "mobility", "mounted", "onfoot", "slow_motion", "clock_", "palm_boost")):
        return "Camera, Movement & Flight"
    if any(w in k for w in ("item", "ammo", "stack", "durability", "supply", "infinite", "equip", "gear", "gather", "blackstar")):
        return "Items & Inventory"
    if any(w in k for w in ("combat", "heal", "stat_", "bounty", "quick_potion", "weapon", "skill_")):
        return "Combat & Stats"
    if any(w in k for w in ("world_", "weather", "wind_", "waypoint", "travel", "marker", "where_am_i", "api7", "pet_", "catch_", "smart_town", "instant_interact")):
        return "World, Time & Exploration"
    return "BSX Core & Diagnostics"


def extract_example_desc(d: Path, meta: dict) -> str:
    if meta.get("description"):
        return str(meta["description"]).strip()
    readme = d / "README.md"
    if readme.is_file():
        for para in readme.read_text(encoding="utf-8", errors="replace").splitlines():
            s = para.strip()
            if s and not s.startswith(("#", "---", "```", "!")):
                return s[:220]
    lua = d / "main.lua"
    if lua.is_file():
        comments = []
        for ln in lua.read_text(encoding="utf-8", errors="replace").splitlines()[:6]:
            s = ln.strip()
            if s.startswith("--"):
                comments.append(s.lstrip("- ").strip())
            elif comments:
                break
        if comments:
            return " ".join(comments)[:220]
    return f"Runnable BSX Lua example ({d.name})."


def collect_examples(root: Path) -> list[dict]:
    items: list[dict] = build_recipes(root)

    lua_root = root / "bsx" / "lua" / "examples"
    if lua_root.is_dir():
        for d in sorted(lua_root.iterdir()):
            if not d.is_dir():
                continue
            sj_path = d / "script.json"
            meta = json.loads(sj_path.read_text(encoding="utf-8")) if sj_path.is_file() else {}
            files = []
            primary = [
                ("main.lua", "lua"),
                ("tweaks.json", "json"),
                ("flow.json", "json"),
                ("settings.ini", "ini"),
                ("script.json", "json"),
            ]
            seen_names: set[str] = set()
            for fname, lang in primary:
                fpath = d / fname
                if fpath.is_file():
                    seen_names.add(fname)
                    files.append({"name": fname, "lang": lang, "code": _read_capped(fpath, lang, 8192)})
            for extra in sorted(d.rglob("*.lua")):
                rel = extra.relative_to(d).as_posix()
                if rel not in seen_names:
                    seen_names.add(rel)
                    files.append({"name": rel, "lang": "lua", "code": _read_capped(extra, "lua", 8192)})
            is_data = bool(meta.get("data_only"))
            tier = "data_only" if is_data else ("changes" if meta.get("changes") else "safe")
            kind = "data_only" if is_data else "lua"
            items.append({
                "id": d.name,
                "title": meta.get("name") or d.name,
                "category": classify_example_domain(d.name, is_data, kind),
                "featured": False,
                "kind": kind,
                "tier": tier,
                "lua_api": meta.get("lua_api") or 1,
                "uses": meta.get("uses") or [],
                "description": extract_example_desc(d, meta),
                "path": f"bsx/lua/examples/{d.name}",
                "files": files,
            })

    native_specs = [
        ("hello_cdal", "Hello CDAL (C++ ASI)", "cpp", "examples/hello_cdal", [
            ("hello_cdal.cpp", root / "examples" / "hello_cdal" / "hello_cdal.cpp", "cpp"),
        ], "Minimal CDAL C++ plugin: process check, worker thread init, cdal::Feature lookup and safe disable on missing IDs."),
        ("shared_hooks", "Shared Hooks (C++ ASI)", "cpp", "examples/shared_hooks", [
            ("shared_hooks.cpp", root / "examples" / "shared_hooks" / "shared_hooks.cpp", "cpp"),
        ], "Coordinated FunctionHook and MidHook installation through cdal::hooks with owner priority ordering."),
        ("hello_bsx", "Hello BSX (C Plugin)", "c", "bsx/examples/hello_bsx.c", [
            ("hello_bsx.c", root / "bsx" / "examples" / "hello_bsx.c", "c"),
        ], "Minimal C plugin using the BSX Plugin ABI to subscribe to lifecycle and game events cleanly."),
        ("fight_tally", "Fight Tally (BSX C SDK)", "c", "bsx/examples/fight_tally", [
            ("fight_tally.c", root / "bsx" / "examples" / "fight_tally" / "fight_tally.c", "c"),
            ("fight_tally.dll.ini", root / "bsx" / "examples" / "fight_tally" / "fight_tally.dll.ini", "ini"),
            ("CMakeLists.txt", root / "bsx" / "examples" / "fight_tally" / "CMakeLists.txt", "cli"),
        ], "Standalone BSX SDK C plugin counting combat hits/kills/revives and persisting totals."),
        ("world_hud", "World HUD (BSX C++)", "cpp", "bsx/examples/world_hud", [
            ("world_hud.cpp", root / "bsx" / "examples" / "world_hud" / "world_hud.cpp", "cpp"),
        ], "Native C++ BSX plugin consuming BSX.Overlay.UI/1, BSX.World/1, and 15-language BSX.Locale/1 for player coordinates, time-of-day, and weather snapshots."),
        ("photo_pose_bridge", "Photo Pose Bridge (BSX C++)", "cpp", "bsx/examples/photo_pose_bridge", [
            ("photo_pose_bridge.cpp", root / "bsx" / "examples" / "photo_pose_bridge" / "photo_pose_bridge.cpp", "cpp"),
            ("photo_pose_service.h", root / "bsx" / "examples" / "photo_pose_bridge" / "photo_pose_service.h", "cpp"),
            ("PhotoPoseBridge.dll.ini", root / "bsx" / "examples" / "photo_pose_bridge" / "PhotoPoseBridge.dll.ini", "ini"),
        ], "Native C++ BSX API 3 Photo Mode bridge pairing with photo_studio_pose over BSX.Lua.Bus/1 and 15-language BSX.Locale/1."),
        ("bsx_selftest", "BSX Selftest (Diagnostics)", "c", "bsx/examples/bsx_selftest", [
            ("bsx_selftest.c", root / "bsx" / "examples" / "bsx_selftest" / "bsx_selftest.c", "c"),
        ], "Comprehensive native diagnostic plugin exercising BSX event streams, snapshot reads, and request tracing."),
    ]
    for eid, title, kind, rel_dir, file_specs, desc in native_specs:
        files = []
        for fname, fpath, lang in file_specs:
            if fpath.is_file():
                files.append({"name": fname, "lang": lang, "code": _read_capped(fpath, lang, 10240)})
        if not files:
            continue
        items.append({
            "id": eid,
            "title": title,
            "category": "Native C / C++",
            "featured": False,
            "kind": "native_cpp",
            "tier": "native_sdk",
            "lua_api": 0,
            "uses": ["cdal.lib"],
            "description": desc,
            "path": rel_dir,
            "files": files,
        })
    return items
