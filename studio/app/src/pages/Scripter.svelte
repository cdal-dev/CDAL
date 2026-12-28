<script lang="ts">
  import { onMount } from "svelte";
  import CodeEditor, { type EditorDiagnostic } from "../lib/CodeEditor.svelte";
  import CopyButton from "../lib/CopyButton.svelte";
  import Icon from "../lib/Icon.svelte";
  import FlowBuilder from "../lib/FlowBuilder.svelte";
  import LuaAiModal from "../lib/LuaAiModal.svelte";
  import NewScriptModal, { type LuaTemplateId, type NewScriptRequest } from "../lib/NewScriptModal.svelte";
  import TweakEditor from "../lib/TweakEditor.svelte";
  import { defaultFlowDocument, parseFlowDocument, type FlowRule } from "../lib/flow_schema";
  import { compileFlow } from "../lib/flow_codegen";
  import ApiReferencePanel, { type ApiSnippet } from "../lib/ApiReferencePanel.svelte";
  import { type BsxApiRequires } from "../lib/bsx_api_catalog";
  import { formatJson, formatLua } from "../lib/highlight";
  import {
    api,
    pickFile,
    pickFolder,
    saveZipFile,
    type CheckItem,
    type CheckReport,
    type DeployOutcome,
    type DevBridgeStatus,
    type ExportLayout,
    type ExportOutcome,
    type GalleryExample,
    type IdRow,
    type InstalledScript,
    type OfflineTestOutcome,
    type PreflightReport,
  } from "../lib/api";
  import { store } from "../lib/store.svelte";
  import { t } from "../lib/i18n.svelte";

  interface OpenTab {
    rel: string;
    saved: string;
    text: string;
  }

  type GroupKey = "All" | "Events & Timers" | "Overlay UI" | "Gameplay & World" | "Items & Bag" | "Stats & CoSave";

  const GROUP_LABELS: { id: GroupKey; label: () => string }[] = [
    { id: "All", label: () => t("All") },
    { id: "Events & Timers", label: () => t("Events & Timers") },
    { id: "Overlay UI", label: () => t("Overlay UI") },
    { id: "Gameplay & World", label: () => t("Gameplay & World") },
    { id: "Items & Bag", label: () => t("Items & Bag") },
    { id: "Stats & CoSave", label: () => t("Stats & CoSave") },
  ];

  const SNIPPETS: ApiSnippet[] = [
    {
      group: "Events & Timers",
      name: "world_ready + frame",
      summary: "Run once on world entry and poll safely on frame",
      code:
        'bsx.on("world_ready", function()\n  bsx.log("world ready!")\nend)\n',
    },
    {
      group: "Events & Timers",
      name: "bsx.after(ms, fn)",
      summary: "Schedule a one-shot callback after N milliseconds",
      code:
        'bsx.after(1000, function()\n  bsx.log("1s timer fired")\nend)\n',
    },
    {
      group: "Overlay UI",
      name: "bsx.ui.panel + controls",
      summary: "Retained Overlay v2 panel with text, checkbox, slider, and button",
      code:
        'local panel = bsx.ui.panel("My Script")\nlocal status_id = panel:text("Ready")\npanel:checkbox("Enabled", false, function(on)\n  panel:set_text(status_id, "Enabled=" .. tostring(on))\nend)\npanel:button("Run", function()\n  bsx.log("clicked")\nend)\n',
    },
    {
      group: "Overlay UI",
      name: "bsx.custom_ui.mount_file (bsx.ui/1)",
      summary: "Mount a declarative ui.json document, push state, and handle events via BSX.CustomUI/1",
      code:
        'local ok, err = bsx.custom_ui.mount_file("main", "ui.json")\nif ok then\n  bsx.custom_ui.set_state("main", { enabled = true, intensity = 72 })\n  bsx.custom_ui.on_event("main", function(ev)\n    bsx.log("UI event: " .. tostring(ev.kind) .. " " .. tostring(ev.node_id))\n  end)\nend\n',
    },
    {
      group: "Overlay UI",
      name: "bsx.ui.hud(title, opts)",
      summary: "Always-on pinned mini HUD visible even when the overlay menu is closed",
      code:
        'local hud = bsx.ui.hud("Mini HUD", { alpha = 0.65, x = 24, y = 24 })\nlocal hud_id = hud:text("HUD Ready")\n',
    },
    {
      group: "Overlay UI",
      name: "panel:set_hud(pinned, alpha, x, y)",
      summary: "Toggle pinned mini HUD mode, opacity, or screen coordinates dynamically",
      code: 'panel:set_hud(true, 0.70, 24, 24)\n',
    },
    {
      group: "Overlay UI",
      name: "bsx.ui.toast(msg, opts)",
      summary: "Show a timed in-game toast notification (info, ok, warn)",
      code: 'bsx.ui.toast("Profile saved", { level = "ok", duration_ms = 2500 })\n',
    },
    {
      group: "Overlay UI",
      name: "panel:hotkey(label, chord, fn)",
      summary: "Add an interactive hotkey rebind widget to an Overlay v2 panel",
      code: 'panel:hotkey("Toggle Key", "f7", function(chord)\n  config.set("Main", "Hotkey", chord)\n  config.save()\nend)\n',
    },
    {
      group: "Gameplay & World",
      name: "game.gameplay.set_damage_dealt / taken",
      summary: "Scale player outgoing damage (0..20) and incoming damage (0=God Mode..5)",
      code:
        'game.gameplay.set_damage_dealt(2.5)\ngame.gameplay.set_damage_taken(0.0)\n',
    },
    {
      group: "Gameplay & World",
      name: "game.gameplay.set_stamina / mp_cost_scale",
      summary: "Infinite stamina or MP (0.0 = free, 1.0 = normal, up to 5.0)",
      code:
        'game.gameplay.set_stamina_cost_scale(0.0)\ngame.gameplay.set_mp_cost_scale(0.0)\n',
    },
    {
      group: "Gameplay & World",
      name: "game.gameplay.set_skill_xp_multiplier",
      summary: "Multiply sublevel skill experience gains (0..100x)",
      code: 'local ok, why = game.gameplay.set_skill_xp_multiplier(4.0)\n',
    },
    {
      group: "Gameplay & World",
      name: "game.gameplay.set_ammo_saving / infinite_items",
      summary: "Infinite ammo saving (bool) and infinite item uses (0=off, 1=keep>1, 2=all)",
      code:
        'game.gameplay.set_ammo_saving(true)\ngame.gameplay.set_infinite_items(1)\n',
    },
    {
      group: "Gameplay & World",
      name: "game.gameplay.set_flight_freedom / cooldown",
      summary: "Bypass no-fly & summon zones (bool) and rest cooldowns (bool)",
      code:
        'game.gameplay.set_flight_freedom(true)\ngame.gameplay.set_no_timewrap_cooldown(true)\n',
    },
    {
      group: "Gameplay & World",
      name: "game.gameplay.set_parry_window_scale / menu_pause",
      summary: "Scale parry window (0.5..5.0) and turn slow menus into full pause (0.0 or nil)",
      code:
        'game.gameplay.set_parry_window_scale(2.0)\ngame.gameplay.set_menu_time_scale(0.0)\n',
    },
    {
      group: "Gameplay & World",
      name: "game.camera.set_fov(degrees_or_nil)",
      summary: "Override camera field of view in degrees (30..140, nil restores native)",
      code: 'local ok, why = game.camera.set_fov(90.0)\n',
    },
    {
      group: "Gameplay & World",
      name: "game.camera Free Cam, Roll & DOF",
      summary: "Detached Photo Free Cam, roll tilt (-180..180), pose read, and DOF override",
      code:
        'game.camera.set_free_cam_speed(25.0)\ngame.camera.set_free_cam(true)\ngame.camera.set_roll(12.0)\ngame.camera.set_dof({ enabled = true, focus_distance = 6.0, aperture = 2.0 })\n',
    },
    {
      group: "Gameplay & World",
      name: "game.world.raycast / ground_height",
      summary: "Cast along camera view ray or sample terrain height at (x, z)",
      code:
        'local hit, why = game.world.raycast(400.0)\nif hit and hit.hit then\n  local gy = game.world.ground_height(hit.x, hit.z)\n  game.world.teleport(hit.x, gy or hit.y, hit.z, nil, true)\nend\n',
    },
    {
      group: "Gameplay & World",
      name: "game.gameplay.craft_cost / map_zoom_scale",
      summary: "Scale crafting material reduction cost (0..1) and world map zoom (0.2..4)",
      code:
        'game.gameplay.set_craft_cost_scale(0.0)\ngame.world.set_map_zoom_scale(1.5)\n',
    },
    {
      group: "Gameplay & World",
      name: "game.appearance.parts / set_part_visibility",
      summary: "Inspect player mesh parts and hide/show/reset individual part visibility",
      code:
        'local parts = game.appearance.parts()\nif parts and parts[1] then\n  game.appearance.set_part_visibility(parts[1].key, 0)\nend\n',
    },
    {
      group: "Gameplay & World",
      name: "game.ui.open_panel / observed_panels",
      summary: "Queue opening a named native UI screen and list observed panel names",
      code:
        'local seen = game.ui.observed_panels()\ngame.ui.open_panel("InventoryEquipmentPanel")\n',
    },
    {
      group: "Gameplay & World",
      name: "game.movement.set_free_fly / speed / jump_scale",
      summary: "Toggle camera-relative Free Fly (WASD/Space/Ctrl/Shift) and scale movement/jump",
      code:
        'game.movement.set_fly_speed(35.0)\ngame.movement.set_free_fly(true)\ngame.movement.set_speed(1.5)\n',
    },
    {
      group: "Gameplay & World",
      name: "game.world.set_game_speed(scale_or_nil)",
      summary: "Override global game speed directly (0.05..5.0, nil restores native)",
      code: 'local ok, why = game.world.set_game_speed(0.5)\n',
    },
    {
      group: "Gameplay & World",
      name: "game.gameplay.set_stealth / no_wanted / shop_price",
      summary: "Hide from NPCs, bypass crime/wanted checks, and scale shop prices",
      code:
        'game.gameplay.set_stealth(true)\ngame.gameplay.set_no_wanted(true)\ngame.gameplay.set_shop_price_scale(0.5)\n',
    },
    {
      group: "Gameplay & World",
      name: "game.world.target()",
      summary: "Read currently locked-on/targeted actor key and snapshot display name",
      code:
        'local tgt = game.world.target()\nif tgt and tgt.actor_key ~= 0 then\n  local nm = tgt.actor and (tgt.actor.display_name or tgt.actor.character_name) or tgt.actor_key\n  bsx.log("Target: " .. tostring(nm))\nend\n',
    },
    {
      group: "Gameplay & World",
      name: "game.character_display_name(row)",
      summary: "Resolve localized display name for a cached CharacterInfo definition row",
      code:
        'local title = game.character_display_name(row) or game.character_name(row)\n',
    },
    {
      group: "Gameplay & World",
      name: "game.gameplay.set_interact_hold",
      summary: "Instant interact hold override (0.0s, or nil for native)",
      code:
        'local ok, why = game.gameplay.set_interact_hold(0.0)\nif not ok then bsx.log("blocked: " .. tostring(why)) end\n',
    },
    {
      group: "Gameplay & World",
      name: "game.gameplay.set_durability_wear",
      summary: "Unbreakable equipment gear (0.0 wear, 1.0 native)",
      code: 'local ok, why = game.gameplay.set_durability_wear(0.0)\n',
    },
    {
      group: "Gameplay & World",
      name: "game.gameplay.set_gather_multiplier",
      summary: "Multiply gathered/looted stackable drops (1..10)",
      code: 'local ok, why = game.gameplay.set_gather_multiplier(3)\n',
    },
    {
      group: "Gameplay & World",
      name: "game.world.teleport",
      summary: "Queue server-thread teleport with optional yaw and ground snap",
      code: 'local ok, why = game.world.teleport(x, y, z, yaw_deg, true)\n',
    },
    {
      group: "Gameplay & World",
      name: "game.world.set_weather / reset_weather",
      summary: "Override volumetric clouds, fog, rain/snow, sun brightness, and wetness (or restore native)",
      code: 'game.world.set_weather({ rain = 1.0, snow = 0.0, precipitation = 1.0, humidity = 0.95, cloudiness = 1.0, fog = 0.52, cloud_density = 0.92, cloud_alpha = 1.0, sun_brightness = 0.36, wetness = 1.0 })\n-- game.world.reset_weather()\n',
    },
    {
      group: "Items & Bag",
      name: "game.item_display_name(row)",
      summary: "Read localized English/game display name for an item row",
      code:
        'local title = game.item_display_name(2075) or game.item_name(2075)\nbsx.log("Item 2075 = " .. tostring(title))\n',
    },
    {
      group: "Items & Bag",
      name: "game.inventory.list + remove",
      summary: "Snapshot occupied bag slots and remove from a slot",
      code:
        'local bag, why = game.inventory.list(128)\nif bag and #bag > 0 then\n  game.inventory.remove(bag[1].bucket, bag[1].index, 1)\nend\n',
    },
    {
      group: "Items & Bag",
      name: "game.equipment.equip / unequip",
      summary: "Equip a bag item (auto-slot nil or explicit slot_tag) and unequip by slot_tag",
      code:
        'game.equipment.equip(bag[1].bucket, bag[1].index)\ngame.equipment.unequip(slot_tag)\n',
    },
    {
      group: "Stats & CoSave",
      name: "game.stats.read + add",
      summary: "Inspect controlled actor stat and queue a delta (0=Hp, 25=Stam, 26=Mp)",
      code:
        'local a = game.player()\nlocal st = a and game.stats.read(a, 0)\nif st then\n  game.stats.add(0, math.min(1000000, math.max(0, st.max - st.current)))\nend\n',
    },
    {
      group: "Stats & CoSave",
      name: "game.stats.add_actor(key, stat_id, delta)",
      summary: "Queue a server-thread stat delta onto any captured/locked actor key",
      code: 'local ok, why = game.stats.add_actor(actor_key, 0, -5000)\n',
    },
    {
      group: "Stats & CoSave",
      name: "bsx.save.get / set",
      summary: "Persist per-save plain tables when [BSX] CoSave=1 is active",
      code:
        'local prev = bsx.save.get("state") or {}\nbsx.save.set("state", prev)\n',
    },
    {
      group: "Stats & CoSave",
      name: "config.set / config.save",
      summary: "Update settings.ini values from Lua UI and write changes to disk",
      code:
        'config.set("Main", "Speed", 1.5)\nconfig.save()\n',
    },
    {
      group: "Overlay UI",
      name: "bsx.tween.to + bsx.audio.play",
      summary: "Animate numeric values smoothly and play WAV audio from script data/",
      code:
        'bsx.tween.to(0, 1, 0.5, { ease = "out_quad", on_update = function(v) end })\nbsx.audio.play("chime.wav", { volume = 0.8 })\n',
    },
    {
      group: "Gameplay & World",
      name: "game.recipes + wind + companions (API 7)",
      summary: "Inspect/tweak recipes, scale wind intensity, and query observed pets",
      code:
        'local rows = game.recipes.find("", 5)\nlocal wind = game.world.wind_scale()\nlocal pets = game.pets.observed()\n',
    },
    {
      group: "Events & Timers",
      name: "fishing_result / pet_summoned (API 7)",
      summary: "React to fishing results, loot pickups, skill unlocks, or pet events",
      code:
        'bsx.on("fishing_result", function(e)\n  bsx.log("Fishing matched=" .. tostring(e.matched))\nend)\n',
    },
    {
      group: "Gameplay & World",
      name: "game.combat / hitstop & speed (API 8)",
      summary: "Scale attack/action speed, knockback, life steal, or trigger hitstop",
      code:
        'game.combat.set_attack_speed_scale(1.25)\ngame.combat.hitstop(80, 0.08)\n',
    },
    {
      group: "Gameplay & World",
      name: "game.vfx.spawn (API 7)",
      summary: "Attach a native .effect to a player socket",
      code:
        'local fx, err = game.vfx.spawn({ path = "effect/weapon/fire_blade_aura.level.effect", attach_actor = game.player(), socket = "Weapon_R" })\n',
    },
    {
      group: "Overlay UI",
      name: "game.audio.post / game.ui.state (API 8)",
      summary: "Trigger Wwise sound events and inspect UI menu/map flags",
      code:
        'local ui = game.ui.state()\nif not (ui and ui.menu_open) then game.audio.post("Play_UI_Confirm") end\n',
    },
    {
      group: "Overlay UI",
      name: 'lib/kit.lua helper kit (debounced INI, HUD & enemies)',
      summary: "Install via + Helper Kit: debounced settings.ini bindings, menu-suppressed HUD draw, enemy filter & cleanup",
      code:
        'local kit = require("lib.kit")\nlocal cfg = kit.settings({ speed = { section = "Main", key = "Speed", kind = "float", default = 1.25, min = 0.5, max = 3.0 } })\nfunction on_unload() kit.cleanup() end\n',
    },
  ];

  const MANIFEST_USES = [
    "ui",
    "bus",
    "snapshots",
    "positions",
    "inventory",
    "definitions",
    "player",
    "world",
    "combat",
    "server_stats",
    "server_commands",
  ];

  let folder = $state<string | null>(store.project);
  let installed = $state<InstalledScript[]>([]);
  let files = $state<string[]>([]);
  let tabs = $state<OpenTab[]>([]);
  let activeRel = $state<string | null>(null);
  let checkReport = $state<CheckReport | null>(null);
  let preflight = $state<PreflightReport | null>(null);
  let offlineResult = $state<OfflineTestOutcome | null>(null);
  let lastDeploy = $state<DeployOutcome | null>(null);
  let busy = $state(false);
  let showCheck = $state(true);
  let outputTab = $state<"check" | "offline" | "log" | "console">("check");
  let devBridge = $state<DevBridgeStatus | null>(null);
  let devPolling = false;
  let replInput = $state("");
  let replBusy = $state(false);
  let replHistory = $state<string[]>([]);
  let replHistIdx = -1;
  let replLog = $state<{ id: number; kind: "cmd" | "out" | "err" | "info"; text: string }[]>([]);
  let replSeq = 0;
  let replLogEl = $state<HTMLDivElement | null>(null);
  let showRef = $state(true);
  let refWide = $state(false);
  let newFileOpen = $state(false);
  let newFileName = $state("");
  let newScriptOpen = $state(false);
  let newScriptInitialTpl = $state<LuaTemplateId>("tweak_pack");
  let aiModalOpen = $state(false);
  let galleryExamples = $state<GalleryExample[]>([]);
  let rightTab = $state<"api" | "ids">("api");
  let outputExpanded = $state(false);
  let draftOutputHeight = $state<number | null>(null);
  let draftLeftWidth = $state<number | null>(null);
  let editorMode = $state<"code" | "form">("code");
  let idQuery = $state("");
  let idKind = $state<string>("all");
  let idRows = $state<IdRow[]>([]);
  let idTotal = $state(0);
  let idSearching = $state(false);
  let idSearchTimer: ReturnType<typeof setTimeout> | null = null;
  let manifestNewId = $state("");
  let iniNewSection = $state("Main");
  let iniNewKey = $state("");
  let iniNewValue = $state("");
  let cursorLine = $state(1);
  let cursorCol = $state(1);

  let rawLogLines = $state<string[]>([]);
  let clearedTailSnap = $state<string[] | null>(null);
  let liveLogPaused = $state(false);
  let liveLogFilter = $state("");
  let liveLogAutoScroll = $state(true);
  let liveLogErr = $state("");
  let liveLogEl = $state<HTMLDivElement | null>(null);

  let codeEditor = $state<ReturnType<typeof CodeEditor> | null>(null);

  const activeTab = $derived(tabs.find((t) => t.rel === activeRel) ?? null);
  const anyDirty = $derived(tabs.some((t) => t.text !== t.saved));
  const hasTweaksFile = $derived(files.some((f) => f.toLowerCase() === "tweaks.json"));
  const hasFlowFile = $derived(files.some((f) => f.toLowerCase() === "flow.json"));
  const canFormat = $derived.by(() => {
    const rel = activeTab?.rel.toLowerCase() ?? "";
    return rel.endsWith(".lua") || rel.endsWith(".json");
  });
  const formKind = $derived.by<"manifest" | "ini" | "tweaks" | "flow" | null>(() => {
    const rel = activeTab?.rel.toLowerCase() ?? "";
    if (rel === "script.json") return "manifest";
    if (rel === "tweaks.json") return "tweaks";
    if (rel === "flow.json") return "flow";
    if (rel.endsWith(".ini")) return "ini";
    return null;
  });
  const parsedManifest = $derived.by<{ obj: Record<string, any> | null; err: string }>(() => {
    if (!activeTab || formKind !== "manifest") return { obj: null, err: "" };
    try {
      const v = JSON.parse(activeTab.text);
      if (!v || typeof v !== "object" || Array.isArray(v)) return { obj: null, err: "script.json must be a JSON object" };
      return { obj: v as Record<string, any>, err: "" };
    } catch (e) {
      return { obj: null, err: String(e) };
    }
  });
  interface IniRow { section: string; key: string; value: string; lineIdx: number }
  const parsedIniRows = $derived.by<IniRow[]>(() => {
    if (!activeTab || formKind !== "ini") return [];
    const rows: IniRow[] = [];
    let section = "";
    const lines = activeTab.text.split(/\r?\n/);
    for (let i = 0; i < lines.length; i++) {
      const trim = lines[i].trim();
      if (!trim || trim.startsWith(";") || trim.startsWith("#")) continue;
      if (trim.startsWith("[") && trim.endsWith("]")) {
        section = trim.slice(1, -1).trim();
        continue;
      }
      const eq = trim.indexOf("=");
      if (eq > 0) {
        rows.push({
          section: section || "Main",
          key: trim.slice(0, eq).trim(),
          value: trim.slice(eq + 1).trim(),
          lineIdx: i,
        });
      }
    }
    return rows;
  });
  const editorDiagnostics = $derived.by<EditorDiagnostic[]>(() => {
    const out: EditorDiagnostic[] = [];
    if (!checkReport || !activeRel) return out;
    const normActive = activeRel.replace(/\\/g, "/").toLowerCase();
    for (const item of checkReport.items) {
      if (item.state !== "fail" && item.state !== "warn") continue;
      for (const loc of item.at) {
        const m = loc.match(/^(.*):(\d+)$/);
        if (!m) continue;
        const normLoc = m[1].replace(/\\/g, "/").toLowerCase();
        if (normLoc !== normActive && normLoc.split("/").pop() !== normActive) continue;
        out.push({
          line: Number(m[2]),
          severity: item.state === "fail" ? "error" : "warning",
          message: `${item.title}: ${item.detail}`,
        });
      }
    }
    return out;
  });
  const effectiveOutputPx = $derived(draftOutputHeight ?? store.outputHeight);
  const effectiveLeftWidthPx = $derived(draftLeftWidth ?? store.scripterSidebarWidth);
  const liveLogLines = $derived.by(() => {
    let lines = rawLogLines;
    if (clearedTailSnap && clearedTailSnap.length) {
      const maxOverlap = Math.min(clearedTailSnap.length, lines.length);
      let matched = 0;
      for (let len = maxOverlap; len >= 1; len--) {
        let same = true;
        for (let k = 0; k < len; k++) {
          if (clearedTailSnap[clearedTailSnap.length - len + k] !== lines[k]) {
            same = false;
            break;
          }
        }
        if (same) {
          matched = len;
          break;
        }
      }
      lines = lines.slice(matched);
    }
    const q = liveLogFilter.trim().toLowerCase();
    return q ? lines.filter((l) => l.toLowerCase().includes(q)) : lines;
  });
  function logLineKind(line: string): "err" | "warn" | "" {
    const l = line.trim().toLowerCase();
    if (!l) return "";
    if (
      /^\d{2}:\d{2}:\d{2}\.\d{3}\s+error\b/.test(l) ||
      /^error\b/.test(l) ||
      /\[\s*(?:error|err|fatal|fail)\s*\]/.test(l) ||
      /\berror:\s/.test(l) ||
      /\bexception\b/.test(l)
    ) {
      return "err";
    }
    if (
      /^\d{2}:\d{2}:\d{2}\.\d{3}\s+warn\b/.test(l) ||
      /^warn(?:ing)?\b/.test(l) ||
      /\[\s*warn(?:ing)?\s*\]/.test(l)
    ) {
      return "warn";
    }
    return "";
  }
  const liveLogCounts = $derived.by(() => {
    let errors = 0;
    let warns = 0;
    for (const line of liveLogLines) {
      const k = logLineKind(line);
      if (k === "err") errors++;
      else if (k === "warn") warns++;
    }
    return { errors, warns };
  });

  async function refreshInstalled() {
    if (!store.game) {
      installed = [];
      return;
    }
    try {
      installed = await api.scripterListScripts(store.game);
    } catch {
      installed = [];
    }
  }

  async function openFolder(dir: string, preferredFile?: string) {
    try {
      const list = await api.scripterListFiles(dir);
      folder = dir;
      files = list;
      tabs = [];
      activeRel = null;
      checkReport = null;
      offlineResult = null;
      lastDeploy = null;
      await store.openProject(dir);
      void refreshPreflight(dir);
      const norm = (p: string) => p.replace(/\\/g, "/").toLowerCase();
      const requested = preferredFile ? list.find((f) => norm(f) === norm(preferredFile)) : undefined;
      const preferred =
        requested ??
        list.find((f) => f === "flow.json") ??
        list.find((f) => f === "main.lua") ??
        list.find((f) => f === "tweaks.json") ??
        list.find((f) => f === "ui.json") ??
        list.find((f) => f.endsWith(".lua")) ??
        list.find((f) => f === "script.json") ??
        list[0];
      if (preferred) await openFile(preferred);
    } catch (e) {
      store.toast(String(e), "error");
    }
  }

  async function pickWorkspace() {
    const dir = await pickFolder(t("Open script folder"), folder ?? store.game);
    if (dir) await openFolder(dir);
  }

  async function refreshFiles() {
    if (!folder) return;
    try {
      files = await api.scripterListFiles(folder);
    } catch (e) {
      store.toast(String(e), "error");
    }
  }

  async function installHelperKit() {
    if (!folder) return;
    try {
      const rel = await api.scripterInstallKit(folder);
      await refreshFiles();
      await openFile(rel);
      store.toast(t("Installed helper module {file}", { file: rel }));
    } catch (e) {
      store.toast(String(e), "error");
    }
  }

  async function openFile(rel: string) {
    if (!folder) return;
    const existing = tabs.find((t) => t.rel === rel);
    if (existing) {
      activeRel = existing.rel;
      return;
    }
    try {
      const content = await api.scripterReadFile(folder, rel);
      tabs = [...tabs, { rel, saved: content, text: content }];
      activeRel = rel;
      if (
        rel.toLowerCase() === "tweaks.json" ||
        rel.toLowerCase() === "flow.json"
      ) {
        editorMode = "form";
      }
      cursorLine = 1;
      cursorCol = 1;
    } catch (e) {
      store.toast(String(e), "error");
    }
  }

  function closeTab(rel: string, e: MouseEvent) {
    e.stopPropagation();
    const idx = tabs.findIndex((t) => t.rel === rel);
    if (idx < 0) return;
    const next = tabs.filter((t) => t.rel !== rel);
    tabs = next;
    if (activeRel === rel) {
      activeRel = next[Math.max(0, idx - 1)]?.rel ?? null;
    }
  }

  async function saveTab(tab: OpenTab): Promise<boolean> {
    if (!folder) return false;
    try {
      await api.scripterWriteFile(folder, tab.rel, tab.text);
      tab.saved = tab.text;
      store.toast(t("Saved {file}", { file: tab.rel }));
      return true;
    } catch (e) {
      store.toast(String(e), "error");
      return false;
    }
  }

  async function saveActive() {
    if (!activeTab) return;
    await saveTab(activeTab);
  }

  async function saveAllDirty(): Promise<boolean> {
    for (const tab of tabs) {
      if (tab.text !== tab.saved) {
        if (!(await saveTab(tab))) return false;
      }
    }
    return true;
  }

  function formatActive() {
    if (!activeTab) return;
    const lower = activeTab.rel.toLowerCase();
    try {
      const formatted = lower.endsWith(".lua")
        ? formatLua(activeTab.text)
        : lower.endsWith(".json")
          ? formatJson(activeTab.text)
          : activeTab.text;
      if (formatted !== activeTab.text) {
        activeTab.text = formatted;
      }
    } catch (e) {
      store.toast(String(e), "error");
    }
  }

  async function pollLiveLog() {
    if (!store.game) {
      rawLogLines = [];
      liveLogErr = "";
      return;
    }
    try {
      const path = `${store.game.replace(/[\\/]+$/, "")}\\BSX\\bsx.log`;
      const lines = await api.tail(path, 160);
      rawLogLines = lines;
      liveLogErr = "";
      if (liveLogAutoScroll) {
        queueMicrotask(() => {
          if (liveLogEl) liveLogEl.scrollTop = liveLogEl.scrollHeight;
        });
      }
    } catch (e) {
      liveLogErr = String(e);
    }
  }

  $effect(() => {
    if (!showCheck || liveLogPaused || !store.game) return;
    void pollLiveLog();
    const intervalMs = outputTab === "log" ? 1000 : 2500;
    const id = setInterval(() => {
      void pollLiveLog();
    }, intervalMs);
    return () => clearInterval(id);
  });

  async function pollDevBridge() {
    if (devPolling) return;
    devPolling = true;
    try {
      devBridge = await api.devBridgeStatus();
    } catch {
      devBridge = null;
    } finally {
      devPolling = false;
    }
  }

  $effect(() => {
    void pollDevBridge();
    const intervalMs = outputTab === "console" ? 1500 : 3500;
    const id = setInterval(() => {
      void pollDevBridge();
    }, intervalMs);
    return () => clearInterval(id);
  });

  async function applyTweakItemSeed(seed: NonNullable<typeof store.pendingTweakItemSeed>) {
    if (!folder) {
      store.toast(t("Open or create a script project first to edit tweaks.json (row #{row}).", { row: seed.row }), "error");
      return;
    }
    const existingTab = tabs.find((x) => x.rel.toLowerCase() === "tweaks.json");
    let raw = existingTab?.text ?? "";
    if (!raw) {
      const hasFile = files.some((f) => f.toLowerCase() === "tweaks.json");
      if (hasFile) {
        try {
          raw = await api.scripterReadFile(folder, "tweaks.json");
        } catch {
          raw = "";
        }
      }
    }
    let obj: Record<string, any> = { schema_version: 5, items: {}, gameplay: {}, hooks: [] };
    if (raw.trim()) {
      try {
        const parsed = JSON.parse(raw);
        if (parsed && typeof parsed === "object" && !Array.isArray(parsed)) obj = parsed;
      } catch {
        // Keep fresh template if existing file is unparseable.
      }
    }
    if (!obj.items || typeof obj.items !== "object" || Array.isArray(obj.items)) obj.items = {};
    const entry: Record<string, any> = {
      max_stack: seed.max_stack > 0 ? seed.max_stack : 99,
    };
    const label = (seed.display_name || seed.internal_name || "").trim();
    if (label) entry.name = label;
    if (seed.max_durability > 0) entry.max_durability = seed.max_durability;
    obj.items[String(seed.row)] = entry;
    const formatted = JSON.stringify(obj, null, 2) + "\n";
    if (!existingTab && !files.some((f) => f.toLowerCase() === "tweaks.json")) {
      await api.scripterWriteFile(folder, "tweaks.json", formatted);
      await refreshFiles();
    }
    await openFile("tweaks.json");
    const targetTab = tabs.find((x) => x.rel.toLowerCase() === "tweaks.json");
    if (targetTab) {
      targetTab.text = formatted;
      activeRel = targetTab.rel;
      editorMode = "form";
    }
    store.toast(t("Added item #{row} to tweaks.json", { row: seed.row }));
  }

  $effect(() => {
    const seed = store.pendingTweakItemSeed;
    if (!seed) return;
    store.pendingTweakItemSeed = null;
    void applyTweakItemSeed(seed);
  });

  const FLOW_GENERATED_HEADER = "-- Generated by CDAL Studio Visual Flow Builder";

  function isHandAuthoredMainLua(raw: string | null | undefined): boolean {
    if (!raw) return false;
    const normalized = raw.replace(/^\uFEFF/, "").trimStart();
    return normalized.length > 0 && !normalized.startsWith(FLOW_GENERATED_HEADER);
  }

  async function canWriteGeneratedFlowMainLua(dir: string): Promise<boolean> {
    let diskFiles: string[];
    try {
      diskFiles = await api.scripterListFiles(dir);
    } catch {
      store.toast(
        "Could not inspect existing script files; Visual Flow overwrite aborted to protect hand-authored code.",
        "error",
      );
      return false;
    }
    const flowOnDisk = diskFiles.some((f) => f.toLowerCase() === "flow.json");
    const mainTab = tabs.find((x) => x.rel.toLowerCase() === "main.lua");
    const mainDiskRel = diskFiles.find((f) => f.toLowerCase() === "main.lua") ?? null;

    let diskHandAuthored = false;
    if (mainDiskRel) {
      try {
        const diskMainRaw = await api.scripterReadFile(dir, mainDiskRel);
        diskHandAuthored = isHandAuthoredMainLua(diskMainRaw);
      } catch {
        store.toast(
          "Could not inspect existing main.lua; Visual Flow overwrite aborted to protect hand-authored code.",
          "error",
        );
        return false;
      }
    }

    const tabHandAuthored = mainTab ? isHandAuthoredMainLua(mainTab.text) : false;
    if (tabHandAuthored || diskHandAuthored) {
      const msg = flowOnDisk
        ? "Cannot overwrite hand-authored main.lua automatically. Create a new Visual Flow script project or remove main.lua first."
        : "Cannot overwrite hand-authored main.lua automatically (this project has no flow.json). Create a new Visual Flow script project instead.";
      store.toast(msg, "error");
      return false;
    }
    return true;
  }

  async function writeGeneratedFlow(
    payload: {
      flowJson: string;
      mainLua: string;
      uses: string[];
      changes: boolean;
      lua_api: number;
    },
    alreadyGuarded = false,
  ): Promise<boolean> {
    if (!folder) return false;
    if (!alreadyGuarded && !(await canWriteGeneratedFlowMainLua(folder))) {
      return false;
    }
    try {
      await api.scripterWriteFile(folder, "flow.json", payload.flowJson);
      await api.scripterWriteFile(folder, "main.lua", payload.mainLua);

      let mfObj: Record<string, any> = {
        name: folder.replace(/[\\/]+$/, "").split(/[\\/]/).pop() || "Visual Flow Mod",
        version: "1.0.0",
        lua_api: payload.lua_api,
        changes: payload.changes,
        uses: payload.uses,
      };
      const existingMfTab = tabs.find((x) => x.rel.toLowerCase() === "script.json");
      let mfRaw = existingMfTab?.text ?? "";
      if (!mfRaw && files.some((f) => f.toLowerCase() === "script.json")) {
        mfRaw = await api.scripterReadFile(folder, "script.json").catch(() => "");
      }
      if (mfRaw.trim()) {
        try {
          const parsed = JSON.parse(mfRaw);
          if (parsed && typeof parsed === "object" && !Array.isArray(parsed)) mfObj = parsed;
        } catch {
          // keep fallback manifest object
        }
      }
      mfObj.lua_api = Math.max(Number(mfObj.lua_api) || 5, payload.lua_api);
      mfObj.changes = payload.changes;
      mfObj.uses = payload.uses;
      const mfText = JSON.stringify(mfObj, null, 2) + "\n";
      await api.scripterWriteFile(folder, "script.json", mfText);

      for (const [rel, text] of [
        ["flow.json", payload.flowJson],
        ["main.lua", payload.mainLua],
        ["script.json", mfText],
      ] as const) {
        const tb = tabs.find((x) => x.rel.toLowerCase() === rel);
        if (tb) {
          tb.text = text;
          tb.saved = text;
        }
      }
      await refreshFiles();
      store.toast(t("Generated main.lua and updated script.json"));
      return true;
    } catch (e) {
      store.toast(String(e), "error");
      return false;
    }
  }

  async function syncGeneratedFlow(payload: {
    flowJson: string;
    mainLua: string;
    uses: string[];
    changes: boolean;
    lua_api: number;
  }): Promise<void> {
    await writeGeneratedFlow(payload, false);
  }

  async function applyFlowSeed(seed: NonNullable<typeof store.pendingFlowSeed>) {
    if (!folder) {
      store.toast(t("Open or create a script project first to add the Inspector seed to flow.json."), "error");
      return;
    }
    if (!(await canWriteGeneratedFlowMainLua(folder))) {
      return;
    }
    const existingTab = tabs.find((x) => x.rel.toLowerCase() === "flow.json");
    let raw = existingTab?.text ?? "";
    if (!raw && files.some((f) => f.toLowerCase() === "flow.json")) {
      raw = await api.scripterReadFile(folder, "flow.json").catch(() => "");
    }
    const baseName = folder.replace(/[\\/]+$/, "").split(/[\\/]/).pop() || "Visual Flow Mod";
    const parsed = raw.trim() ? parseFlowDocument(raw) : { doc: defaultFlowDocument(baseName), error: "" };
    const doc = parsed.doc ?? defaultFlowDocument(baseName);
    const makeTriggerFromEvent = (evName: string | undefined, summary: string | undefined): FlowRule["trigger"] => {
      const n = (evName ?? "").toLowerCase();
      if (n === "world_ready") return { kind: "on_world_ready" };
      if (n === "battle_state" || n === "battle_state_after") {
        return summary?.includes("in_battle=false") ? { kind: "on_battle_end" } : { kind: "on_battle_start" };
      }
      if (n === "equip" || n === "unequip" || n === "equip_applied" || n === "unequip_applied" || n === "equip_after" || n === "unequip_after" || n === "weapon_swap" || n === "weapon_swap_after") {
        return { kind: "on_equip_change" };
      }
      if (n === "save_load" || n === "save_loaded" || n === "save_load_after" || n === "load_request" || n === "load_request_after") return { kind: "on_save_load" };
      if (n === "hit" || n === "death" || n === "revive") return { kind: "on_battle_start" };
      if (n === "stat_change" || n === "quick_slot_use" || n === "quick_slot_use_after" || n === "zone_changed" || n === "weather_changed") {
        return { kind: "on_frame_interval", interval_ms: 500 };
      }
      if (n === "fishing_result") return { kind: "on_fishing_result" };
      if (n === "loot_pickup") return { kind: "on_loot_pickup" };
      if (n === "skill_learned") return { kind: "on_skill_learned" };
      if (n === "pet_summoned") return { kind: "on_pet_summoned" };
      if (n === "quest_dialogue") return { kind: "on_quest_dialogue" };
      if (n === "journal_unlocked") return { kind: "on_journal_unlocked" };
      if (n === "minigame_record") return { kind: "on_minigame_record" };
      if (n === "boss_rush_event") return { kind: "on_boss_rush_event" };
      if (n === "weapon_draw") return { kind: "weapon_draw", state: "any" };
      if (n === "mount_changed") return { kind: "on_mount_changed" };
      if (n === "grab_changed") return { kind: "on_grab_changed" };
      if (n === "attack_hit") return { kind: "on_attack_hit" };
      if (n === "kill") return { kind: "on_kill" };
      if (n === "just_action") return { kind: "on_just_action" };
      if (n === "groggy_changed") return { kind: "on_groggy_changed" };
      if (n === "buff_applied") return { kind: "on_buff_applied" };
      if (n === "buff_removed") return { kind: "on_buff_removed" };
      if (n === "interaction_request" || n === "interaction_received" || n === "interaction_result") {
        return { kind: `on_${n}`, interaction_name: summary?.match(/ interaction_name=(.+)$/)?.[1] };
      }
      if (n === "key") return { kind: "on_hotkey", hotkey: "f8" };
      return { kind: "on_world_ready" };
    };
    const rule: FlowRule =
      seed.kind === "give_item"
        ? {
            id: `seed_${Date.now()}`,
            name: `Give ${seed.label}`,
            enabled: true,
            trigger: { kind: "on_hotkey", hotkey: "f7" },
            conditions: [],
            actions: [{ kind: "give_item", row: seed.itemRow ?? 0, count: 1 }],
          }
        : seed.kind === "event_trigger"
          ? {
              id: `seed_${Date.now()}`,
              name: `On ${seed.eventName || seed.label}`,
              enabled: true,
              trigger: makeTriggerFromEvent(seed.eventName, seed.eventSummary),
              conditions: [],
              actions: [
                {
                  kind: "log_message",
                  message: `Observed ${seed.eventName ?? "event"}${seed.eventSummary ? `: ${seed.eventSummary}` : ""}`,
                },
              ],
            }
          : {
              id: `seed_${Date.now()}`,
              name: seed.label,
              enabled: true,
              trigger: { kind: "on_hotkey", hotkey: "f8" },
              conditions: [],
              actions: [
                {
                  kind: "teleport",
                  x: seed.x ?? 0,
                  y: seed.y ?? 0,
                  z: seed.z ?? 0,
                  yaw_deg: seed.yaw_deg ?? 0,
                  snap_ground: true,
                },
              ],
            };
    doc.rules.push(rule);
    const nextFlow = JSON.stringify(doc, null, 2) + "\n";
    const compiled = compileFlow(doc);
    const synced = await writeGeneratedFlow(
      {
        flowJson: nextFlow,
        mainLua: compiled.lua,
        uses: compiled.uses,
        changes: compiled.changes,
        lua_api: compiled.lua_api,
      },
      true,
    );
    if (!synced) return;
    await openFile("flow.json");
    const targetTab = tabs.find((x) => x.rel.toLowerCase() === "flow.json");
    if (targetTab) {
      targetTab.text = nextFlow;
      targetTab.saved = nextFlow;
      activeRel = targetTab.rel;
      editorMode = "form";
    }
  }

  $effect(() => {
    const seed = store.pendingFlowSeed;
    if (!seed) return;
    store.pendingFlowSeed = null;
    void applyFlowSeed(seed);
  });

  async function hotReloadActive() {
    if (!folder) return;
    busy = true;
    try {
      if (!(await saveAllDirty())) return;
      const base = folder.replace(/[\\/]+$/, "").split(/[\\/]/).pop() ?? "";
      const targetFolder = base || null;
      const res = await api.devBridgeReload(targetFolder);
      if (!res.connected) {
        store.toast(res.error ?? t("Game Dev Bridge is offline (enable DevMode=1 in BSX.Lua.dll.ini)."), "error");
        return;
      }
      if (!res.ok) {
        store.toast(res.error ?? t("Hot reload failed"), "error");
        return;
      }
      void pollLiveLog();
      void pollDevBridge();
      void refreshInstalled();
      store.toast(
        t("Hot reloaded {id} ({state})", {
          id: res.folder ?? targetFolder ?? "scripts",
          state: res.display_state ?? res.state ?? "on",
        }),
      );
    } catch (e) {
      store.toast(String(e), "error");
    } finally {
      busy = false;
    }
  }

  async function previewTweaksLive(jsonText: string) {
    try {
      const res = await api.devBridgeTweaksPreview(jsonText);
      if (!res.connected || !res.ok) {
        store.toast(res.error ?? t("Live Preview failed"), "error");
        return;
      }
      store.toast(t("Live Preview active ({n} rule(s) applied)", { n: res.applied }));
    } catch (e) {
      store.toast(String(e), "error");
    }
  }

  async function revertTweaksLive() {
    try {
      const res = await api.devBridgeTweaksRevert();
      if (!res.connected || !res.ok) {
        store.toast(res.error ?? t("Revert Preview failed"), "error");
        return;
      }
      store.toast(t("Live Preview reverted"));
    } catch (e) {
      store.toast(String(e), "error");
    }
  }

  async function runRepl() {
    const cmd = replInput.trim();
    if (!cmd || replBusy) return;
    replBusy = true;
    replInput = "";
    replHistIdx = -1;
    replHistory = [cmd, ...replHistory.filter((h) => h !== cmd).slice(0, 49)];
    replLog = [...replLog.slice(-199), { id: ++replSeq, kind: "cmd", text: `> ${cmd}` }];
    try {
      const res = await api.devBridgeEval(cmd);
      if (!res.connected) {
        replLog = [
          ...replLog.slice(-199),
          {
            id: ++replSeq,
            kind: "err",
            text: res.error ?? t("Game Dev Bridge is offline (enable DevMode=1 in BSX.Lua.dll.ini)."),
          },
        ];
      } else {
        const lines = res.output.filter((l) => l !== `> ${cmd}`);
        const additions = lines.map((l) => ({
          id: ++replSeq,
          kind: "out" as const,
          text: l,
        }));
        if (!res.ok && res.error && !lines.includes(res.error)) {
          additions.push({ id: ++replSeq, kind: "out" as const, text: res.error });
        }
        replLog = [
          ...replLog.slice(-199),
          ...additions.map((a) => ({
            ...a,
            kind: !res.ok && a === additions[additions.length - 1] ? ("err" as const) : a.kind,
          })),
        ];
      }
      void pollDevBridge();
    } catch (e) {
      replLog = [...replLog.slice(-199), { id: ++replSeq, kind: "err", text: String(e) }];
    } finally {
      replBusy = false;
      queueMicrotask(() => {
        if (replLogEl) replLogEl.scrollTop = replLogEl.scrollHeight;
      });
    }
  }

  function replKeydown(e: KeyboardEvent) {
    if (e.key === "Enter") {
      e.preventDefault();
      void runRepl();
    } else if (e.key === "ArrowUp") {
      if (!replHistory.length) return;
      e.preventDefault();
      replHistIdx = Math.min(replHistIdx + 1, replHistory.length - 1);
      replInput = replHistory[replHistIdx];
    } else if (e.key === "ArrowDown") {
      if (!replHistory.length) return;
      e.preventDefault();
      if (replHistIdx <= 0) {
        replHistIdx = -1;
        replInput = "";
      } else {
        replHistIdx -= 1;
        replInput = replHistory[replHistIdx];
      }
    }
  }

  async function refreshPreflight(dir: string | null = folder) {
    if (!dir || !store.game) {
      preflight = null;
      return;
    }
    try {
      preflight = await api.scripterPreflight(dir, store.game);
    } catch {
      preflight = null;
    }
  }

  async function enableMissingPreflight() {
    if (!store.game || !preflight) return;
    const missing = preflight.items.filter((i) => !i.ok);
    if (!missing.length) return;
    busy = true;
    try {
      const updates: [string, string][] = missing.map((i) => [i.key, i.wanted]);
      await api.bsxConfigSet(store.game, updates);
      await refreshPreflight();
      store.toast(t("Enabled {count} BSX INI setting(s)", { count: updates.length }));
    } catch (e) {
      store.toast(String(e), "error");
    } finally {
      busy = false;
    }
  }

  async function jumpToLoc(loc: string) {
    if (!folder) return;
    const m = loc.match(/^(.*?):(\d+)$/);
    const relTarget = m ? m[1] : loc;
    const lineTarget = m ? Math.max(1, Number(m[2])) : 1;
    const normTarget = relTarget.replace(/\\/g, "/").toLowerCase();
    const matchedRel =
      files.find((f) => f.replace(/\\/g, "/").toLowerCase() === normTarget) ??
      files.find((f) => f.replace(/\\/g, "/").split("/").pop()?.toLowerCase() === normTarget.split("/").pop());
    if (!matchedRel) return;
    await openFile(matchedRel);
    queueMicrotask(() => {
      codeEditor?.jumpToLine(lineTarget);
    });
  }

  async function importZipMod() {
    if (!store.game) {
      store.toast(t("Set the game folder in Set up first."), "error");
      return;
    }
    const zipPath = await pickFile(t("Import BSX Lua .zip"), ["zip"], folder ?? store.game);
    if (!zipPath) return;
    busy = true;
    try {
      const imp = await api.scripterImportZip(zipPath, store.game);
      await refreshInstalled();
      await openFolder(imp.target_folder);
      store.toast(t("Imported {id}", { id: imp.script_id }));
    } catch (e) {
      store.toast(String(e), "error");
    } finally {
      busy = false;
    }
  }

  async function toggleScriptEnabled(s: InstalledScript, e: MouseEvent) {
    e.stopPropagation();
    if (!store.game) return;
    busy = true;
    try {
      const updated = await api.scripterSetEnabled(store.game, s.id, !s.enabled);
      await refreshInstalled();
      if (folder && folder.toLowerCase() === s.folder.toLowerCase()) {
        await openFolder(updated.folder);
      }
    } catch (err) {
      store.toast(String(err), "error");
    } finally {
      busy = false;
    }
  }

  let exportModalOpen = $state(false);
  let exportLayout = $state<ExportLayout>("bin64_root");
  let lastExport = $state<ExportOutcome | null>(null);

  async function toggleScriptApproval(s: InstalledScript, e: MouseEvent) {
    e.stopPropagation();
    if (!store.game) return;
    busy = true;
    try {
      const hasMissingCaps = !s.native && (s.missing_caps?.length ?? 0) > 0;
      if (hasMissingCaps) {
        const res = await api.scripterApproveWithCaps(store.game, s.id);
        await refreshInstalled();
        await refreshPreflight();
        const extra = res.enabled_caps.length ? ` (+ ${res.enabled_caps.join(", ")})` : "";
        store.toast(
          t("Approved {id}{caps}", { id: s.id, caps: extra }) +
            (res.restart_required ? `: ${t("restart game once to apply BSX INI changes")}` : ""),
          "ok",
        );
      } else {
        await api.scripterSetApproval(store.game, s.id, s.needs_approval);
        await refreshInstalled();
      }
    } catch (err) {
      store.toast(String(err), "error");
    } finally {
      busy = false;
    }
  }

  async function openVscode() {
    if (!folder) return;
    try {
      const r = await api.scripterOpenVscode(folder, store.settings.sdk ?? null);
      if (r.launched) {
        store.toast(t("Opened in VS Code (.luarc.json updated)"));
      } else {
        store.toast(t("Wrote {file}", { file: r.luarc_path }));
      }
    } catch (e) {
      store.toast(String(e), "error");
    }
  }

  function startOutputResize(e: MouseEvent) {
    e.preventDefault();
    const startY = e.clientY;
    const startH = effectiveOutputPx;
    const scale = (store.uiScale || 100) / 100;
    outputExpanded = false;
    const onMove = (ev: MouseEvent) => {
      draftOutputHeight = Math.max(120, Math.min(640, Math.round(startH + (startY - ev.clientY) / scale)));
    };
    const onUp = () => {
      window.removeEventListener("mousemove", onMove);
      window.removeEventListener("mouseup", onUp);
      if (draftOutputHeight !== null) {
        const finalH = draftOutputHeight;
        draftOutputHeight = null;
        void store.setOutputHeight(finalH);
      }
    };
    window.addEventListener("mousemove", onMove);
    window.addEventListener("mouseup", onUp);
  }

  function startLeftResize(e: MouseEvent) {
    e.preventDefault();
    const startX = e.clientX;
    const startW = effectiveLeftWidthPx;
    const scale = (store.uiScale || 100) / 100;
    const onMove = (ev: MouseEvent) => {
      draftLeftWidth = Math.max(220, Math.min(640, Math.round(startW + (ev.clientX - startX) / scale)));
    };
    const onUp = () => {
      window.removeEventListener("mousemove", onMove);
      window.removeEventListener("mouseup", onUp);
      if (draftLeftWidth !== null) {
        const finalW = draftLeftWidth;
        draftLeftWidth = null;
        void store.setScripterSidebarWidth(finalW);
      }
    };
    window.addEventListener("mousemove", onMove);
    window.addEventListener("mouseup", onUp);
  }

  function resetLeftWidth() {
    draftLeftWidth = null;
    void store.setScripterSidebarWidth(290);
  }

  async function runCheck() {
    if (!folder) return;
    busy = true;
    try {
      if (!(await saveAllDirty())) return;
      checkReport = await api.check(folder);
      await refreshPreflight(folder);
      outputTab = "check";
      showCheck = true;
    } catch (e) {
      store.toast(String(e), "error");
    } finally {
      busy = false;
    }
  }

  async function runOfflineTest() {
    if (!folder) return;
    busy = true;
    try {
      if (!(await saveAllDirty())) return;
      offlineResult = await api.scripterTestOffline(folder, store.settings.sdk ?? null);
      outputTab = "offline";
      showCheck = true;
    } catch (e) {
      store.toast(String(e), "error");
    } finally {
      busy = false;
    }
  }

  async function deployAndApprove() {
    if (!folder) return;
    if (!store.game) {
      store.toast(t("Set the game's bin64 folder in Set up first."), "error");
      return;
    }
    busy = true;
    try {
      if (!(await saveAllDirty())) return;
      const out = await api.scripterDeployApprove(folder, store.game, null);
      lastDeploy = out;
      await refreshInstalled();
      await refreshPreflight(folder);
      if (preflight && preflight.missing_count > 0) {
        outputTab = "check";
        showCheck = true;
      } else if (outputTab === "log") {
        void pollLiveLog();
      }
      store.toast(t("Deployed and approved {id}", { id: out.script_id }));
    } catch (e) {
      store.toast(String(e), "error");
    } finally {
      busy = false;
    }
  }

  async function createNewFile() {
    if (!folder) return;
    const rel = newFileName.trim();
    if (!rel) return;
    try {
      await api.scripterWriteFile(folder, rel, "");
      newFileName = "";
      newFileOpen = false;
      await refreshFiles();
      await openFile(rel);
    } catch (e) {
      store.toast(String(e), "error");
    }
  }

  function openNewScript(tpl: LuaTemplateId = "tweak_pack") {
    newScriptInitialTpl = tpl;
    newScriptOpen = true;
  }

  async function openOrCreateTweaks() {
    if (!folder) return;
    if (!hasTweaksFile) {
      const starter = JSON.stringify({ schema_version: 5, gameplay: {}, items: {}, hooks: [] }, null, 2) + "\n";
      await api.scripterWriteFile(folder, "tweaks.json", starter);
      await refreshFiles();
      store.toast(t("Created {file}", { file: "tweaks.json" }));
    }
    const existingName = files.find((f) => f.toLowerCase() === "tweaks.json") ?? "tweaks.json";
    await openFile(existingName);
    editorMode = "form";
  }

  async function openOrCreateFlow() {
    if (!folder) return;
    if (!hasFlowFile) {
      if (!(await canWriteGeneratedFlowMainLua(folder))) {
        return;
      }
      const modLabel = folder.replace(/[\\/]+$/, "").split(/[\\/]/).pop() || "Visual Flow Mod";
      const starter = JSON.stringify(defaultFlowDocument(modLabel), null, 2) + "\n";
      await api.scripterWriteFile(folder, "flow.json", starter);
      await refreshFiles();
      store.toast(t("Created {file}", { file: "flow.json" }));
    }
    const existingName = files.find((f) => f.toLowerCase() === "flow.json") ?? "flow.json";
    await openFile(existingName);
    editorMode = "form";
  }

  function openInUiDesigner() {
    if (!folder) return;
    store.pendingUiDesignerMod = folder;
    store.page = "uidesigner";
  }

  async function createNewScript(req: NewScriptRequest) {
    if (!req.name.trim()) {
      store.toast(t("Give the mod a name first."), "error");
      return;
    }
    const baseParent =
      (store.game ? `${store.game}\\BSX\\scripts` : null) ??
      (await pickFolder(t("Choose parent folder for the new script")));
    if (!baseParent) return;
    try {
      let c;
      if (req.mode === "gallery") {
        c = await api.scripterCloneExample(
          store.settings.sdk ?? null,
          req.galleryId,
          baseParent,
          req.name.trim(),
          store.settings.author ?? "",
        );
      } else {
        c = await api.scaffoldCreate({
          flavor: "lua",
          name: req.name.trim(),
          author: store.settings.author ?? "",
          parent: baseParent,
          sdk: store.settings.sdk ?? null,
          template: req.mode === "features" ? null : req.template,
          features: req.mode === "features" ? req.features : null,
        });
      }
      newScriptOpen = false;
      await openFolder(c.folder);
      await refreshInstalled();
      store.toast(t("Made {folder}", { folder: c.folder }));
    } catch (e) {
      store.toast(String(e), "error");
    }
  }

  async function refreshGallery() {
    try {
      galleryExamples = await api.scripterListExamples(store.settings.sdk ?? null);
    } catch {
      galleryExamples = [];
    }
  }

  async function runIdSearch() {
    idSearching = true;
    try {
      const res = await api.search(
        idQuery.trim(),
        { kind: idKind === "all" ? null : idKind, include_retired: false },
        40,
      );
      idRows = res.rows;
      idTotal = res.total;
    } catch {
      idRows = [];
      idTotal = 0;
    } finally {
      idSearching = false;
    }
  }

  function scheduleIdSearch() {
    if (idSearchTimer) clearTimeout(idSearchTimer);
    idSearchTimer = setTimeout(() => {
      void runIdSearch();
    }, 110);
  }

  $effect(() => {
    if (rightTab === "ids" && idRows.length === 0 && !idSearching) {
      void runIdSearch();
    }
  });

  function updateManifestField(mutator: (obj: Record<string, any>) => void) {
    if (!activeTab || formKind !== "manifest" || !parsedManifest.obj) return;
    const clone = JSON.parse(JSON.stringify(parsedManifest.obj)) as Record<string, any>;
    mutator(clone);
    activeTab.text = JSON.stringify(clone, null, 2) + "\n";
  }

  function updateIniRow(lineIdx: number, nextVal: string) {
    if (!activeTab || formKind !== "ini") return;
    const lines = activeTab.text.split(/\r?\n/);
    if (lineIdx < 0 || lineIdx >= lines.length) return;
    const eq = lines[lineIdx].indexOf("=");
    if (eq <= 0) return;
    lines[lineIdx] = `${lines[lineIdx].slice(0, eq + 1)}${nextVal}`;
    activeTab.text = lines.join("\n");
  }

  function deleteIniRow(lineIdx: number) {
    if (!activeTab || formKind !== "ini") return;
    const lines = activeTab.text.split(/\r?\n/);
    if (lineIdx < 0 || lineIdx >= lines.length) return;
    lines.splice(lineIdx, 1);
    activeTab.text = lines.join("\n");
  }

  function addIniRow() {
    if (!activeTab || formKind !== "ini") return;
    const sec = iniNewSection.trim() || "Main";
    const key = iniNewKey.trim();
    if (!key) return;
    const val = iniNewValue.trim();
    const lines = activeTab.text.split(/\r?\n/);
    const secIdx = lines.findIndex((l) => l.trim().toLowerCase() === `[${sec.toLowerCase()}]`);
    if (secIdx >= 0) {
      let insertAt = secIdx + 1;
      while (insertAt < lines.length && !lines[insertAt].trim().startsWith("[")) insertAt++;
      lines.splice(insertAt, 0, `${key}=${val}`);
    } else {
      if (lines.length && lines[lines.length - 1] !== "") lines.push("");
      lines.push(`[${sec}]`, `${key}=${val}`);
    }
    activeTab.text = lines.join("\n");
    iniNewKey = "";
    iniNewValue = "";
  }

  async function mutateScriptManifest(mutator: (obj: Record<string, any>) => void, silent = false) {
    if (!folder) return;
    try {
      const openSj = tabs.find((x) => x.rel.toLowerCase() === "script.json");
      const raw = openSj ? openSj.text : await api.scripterReadFile(folder, "script.json");
      const obj = JSON.parse(raw) as Record<string, any>;
      mutator(obj);
      const nextText = JSON.stringify(obj, null, 2) + "\n";
      if (openSj) {
        openSj.text = nextText;
        await saveTab(openSj);
      } else {
        await api.scripterWriteFile(folder, "script.json", nextText);
      }
      if (!silent) store.toast(t("Updated script.json"));
    } catch (e) {
      store.toast(String(e), "error");
    }
  }

  async function addIdsToManifest(names: string[], insertIntoEditor = false) {
    if (insertIntoEditor && activeTab && activeTab.rel.toLowerCase().endsWith(".lua") && names.length) {
      const before = codeEditor?.textBeforeCursor() ?? "";
      const insideQuotes = /["'][A-Za-z0-9_:]*$/.test(before);
      insertSnippet(insideQuotes ? names[0] : `"${names[0]}"`);
    }
    if (!folder) return;
    await mutateScriptManifest((obj) => {
      const arr = Array.isArray(obj.needs_ids) ? ([...obj.needs_ids] as string[]) : [];
      for (const n of names) {
        if (n && !arr.includes(n)) arr.push(n);
      }
      obj.needs_ids = arr;
    });
  }

  async function applyApiRequiresToManifest(req: BsxApiRequires) {
    if (!folder) return;
    await mutateScriptManifest((obj) => {
      const targetApi = Math.max(
        Number(obj.lua_api) || 1,
        req.minApi,
        req.uses.length > 0 ? 4 : 1,
        req.changes ? 3 : 1,
      );
      obj.lua_api = targetApi;
      if (req.changes) obj.changes = true;
      const arr = Array.isArray(obj.uses) ? ([...obj.uses] as string[]) : [];
      for (const u of req.uses) {
        if (u && !arr.includes(u)) arr.push(u);
      }
      if (arr.length) obj.uses = arr;
    }, true);
    if (req.ini.length) {
      store.toast(`${t("Updated script.json")} (${req.ini.join(", ")})`);
    } else {
      store.toast(t("Updated script.json"));
    }
  }

  function hasQuickFix(item: CheckItem): boolean {
    if (item.state !== "fail" && item.state !== "warn") return false;
    return item.id === "lua_api" || item.id === "lua_tiers" || item.id === "lua_ids_undeclared";
  }

  async function applyQuickFix(item: CheckItem) {
    if (!folder) return;
    await mutateScriptManifest((obj) => {
      if (item.id === "lua_api") {
        const m = item.detail.match(/"lua_api":\s*(\d+)/);
        if (m) obj.lua_api = Math.max(Number(obj.lua_api) || 1, Number(m[1]));
        const uses = Array.isArray(obj.uses) ? ([...obj.uses] as string[]) : [];
        for (const cap of ["ui", "bus", "server_commands"]) {
          if (item.detail.includes(`"${cap}"`) && !uses.includes(cap)) uses.push(cap);
        }
        obj.uses = uses;
      } else if (item.id === "lua_tiers") {
        if (item.detail.includes('"changes": true')) {
          obj.changes = true;
          if ((Number(obj.lua_api) || 1) < 3) obj.lua_api = 3;
        }
        if (item.detail.includes('"native": true')) {
          obj.native = true;
          if ((Number(obj.lua_api) || 1) < 3) obj.lua_api = 3;
        }
      } else if (item.id === "lua_ids_undeclared") {
        const prefix = "Missing from needs_ids: ";
        const idx = item.detail.indexOf(prefix);
        if (idx >= 0) {
          const missing = item.detail
            .slice(idx + prefix.length)
            .split(",")
            .map((s) => s.trim())
            .filter(Boolean);
          const arr = Array.isArray(obj.needs_ids) ? ([...obj.needs_ids] as string[]) : [];
          for (const idName of missing) {
            if (!arr.includes(idName)) arr.push(idName);
          }
          obj.needs_ids = arr;
        }
      }
    }, true);
    await runCheck();
  }

  function openExportModal() {
    if (!folder) return;
    lastExport = null;
    exportModalOpen = true;
  }

  async function runExportZip() {
    if (!folder) return;
    const baseName = folder.replace(/[\\/]+$/, "").split(/[\\/]/).pop() || "bsx-mod";
    const outPath = await saveZipFile(t("Export Nexus .zip"), `${baseName}.zip`);
    if (!outPath) return;
    busy = true;
    try {
      if (!(await saveAllDirty())) return;
      const out = await api.scripterExportZip(folder, outPath, exportLayout);
      lastExport = out;
      if (out.warnings.length) {
        store.toast(
          t("Exported {count} files ({warn} check notice(s))", {
            count: out.files_packed,
            warn: out.warnings.length,
          }),
          "ok",
        );
      } else {
        store.toast(t("Exported {file} ({count} files)", { file: out.zip_path, count: out.files_packed }));
      }
    } catch (e) {
      store.toast(String(e), "error");
    } finally {
      busy = false;
    }
  }

  function splitLogLocs(line: string): { text: string; loc?: string }[] {
    const parts: { text: string; loc?: string }[] = [];
    const re = /([A-Za-z0-9_./\\-]+\.lua):(\d+)/g;
    let last = 0;
    let m: RegExpExecArray | null;
    while ((m = re.exec(line)) !== null) {
      if (m.index > last) parts.push({ text: line.slice(last, m.index) });
      parts.push({ text: m[0], loc: `${m[1]}:${m[2]}` });
      last = m.index + m[0].length;
    }
    if (last < line.length) parts.push({ text: line.slice(last) });
    return parts.length ? parts : [{ text: line }];
  }

  function onEditorZoom(delta: number) {
    void store.setEditorFontSize(store.editorFontSize + delta);
  }

  function insertSnippet(code: string) {
    if (!activeTab) return;
    if (codeEditor) {
      codeEditor.insertAtCursor(code);
      return;
    }
    activeTab.text = activeTab.text + (activeTab.text.endsWith("\n") || !activeTab.text ? "" : "\n") + code;
  }

  onMount(() => {
    void refreshInstalled();
    void refreshGallery();
    if (store.pendingScriptOpen) {
      const req = store.pendingScriptOpen;
      store.pendingScriptOpen = null;
      void openFolder(req.folder, req.file);
    } else if (folder) {
      void openFolder(folder);
    }
  });

  $effect(() => {
    const req = store.pendingScriptOpen;
    if (!req) return;
    store.pendingScriptOpen = null;
    void openFolder(req.folder, req.file);
  });

  async function enableDevModeFromConsole() {
    if (!store.game) return;
    try {
      await api.bsxConfigSet(store.game, [["Lua.DevMode", "1"]]);
      store.toast(t("Enabled [Lua] DevMode=1. Restart Crimson Desert to connect Dev Bridge."));
    } catch (e) {
      store.toast(String(e), "error");
    }
  }

  function scripterWindowKeydown(e: KeyboardEvent) {
    if ((e.ctrlKey || e.metaKey) && !e.altKey && !e.shiftKey && e.key.toLowerCase() === "s") {
      if (activeTab) {
        e.preventDefault();
        void saveActive();
      }
      return;
    }
    if (!e.ctrlKey && !e.metaKey && e.shiftKey && e.altKey && e.key.toLowerCase() === "f") {
      if (canFormat && !(formKind && editorMode === "form")) {
        e.preventDefault();
        formatActive();
      }
    }
  }
</script>

<svelte:window onkeydown={scripterWindowKeydown} />

<div class="workbench">
  <div class="toolbar">
    <div class="row wrap grow">
      <button onclick={pickWorkspace}><Icon name="folder" size={15} />{t("Open folder")}</button>
      <button onclick={() => openNewScript("tweak_pack")}><Icon name="plus" size={15} />{t("New script")}</button>
      {#if folder}
        <span class="mono small muted path-pill" title={folder}>{folder}</span>
      {/if}
    </div>
    <div class="row wrap toolbar-actions">
      {#if !showRef}
        <button onclick={() => (showRef = true)}>{t("API Reference")}</button>
      {/if}
      <button onclick={() => (aiModalOpen = true)} disabled={!folder || busy} title={t("Write or update this Lua mod with an AI agent")}>
        <Icon name="robot" size={15} />{t("AI Assist")}
      </button>
      <button onclick={openVscode} disabled={!folder} title=".luarc.json">
        <Icon name="code" size={15} />{t("VS Code")}
      </button>
      <button onclick={formatActive} disabled={!canFormat || (!!formKind && editorMode === "form")} title="Shift+Alt+F">
        <Icon name="wand" size={15} />{t("Format")}
      </button>
      <button onclick={saveActive} disabled={!activeTab || activeTab.text === activeTab.saved}>
        {t("Save")} (Ctrl+S)
      </button>
      <button onclick={runCheck} disabled={!folder || busy}>
        <Icon name="check" size={15} />{t("Check")}
      </button>
      <button onclick={runOfflineTest} disabled={!folder || busy}>
        <Icon name="code" size={15} />{t("Test Offline")}
      </button>
      <button onclick={openExportModal} disabled={!folder || busy}>
        <Icon name="ship" size={15} />{t("Export .zip")}
      </button>
      <button
        onclick={hotReloadActive}
        disabled={!folder || busy || !devBridge?.connected}
        title={devBridge?.connected ? t("Hot reload active script inside the running game") : t("Requires running game with [Lua] DevMode=1")}
      >
        <Icon name="refresh" size={15} />{t("Hot Reload")}
      </button>
      <button class="primary" onclick={deployAndApprove} disabled={!folder || busy}>
        <Icon name="play" size={15} />{t("Deploy & Approve")}
      </button>
    </div>
  </div>

  <div class="panes" class:ref-hidden={!showRef} class:ref-wide={showRef && refWide} style:--left-pane-w={`${effectiveLeftWidthPx}px`}>
    <aside class="pane left">
      <div class="pane-head">
        <span>{t("Installed scripts")}</span>
        <div class="row">
          <button class="head-chip" onclick={importZipMod} disabled={!store.game || busy}>{t("Import .zip")}</button>
          <button class="icon-btn" title={t("Refresh")} onclick={refreshInstalled}><Icon name="refresh" size={13} /></button>
        </div>
      </div>
      <div class="tree-list">
        {#if !store.game}
          <div class="muted small empty-msg">{t("Set the game folder in Set up to list BSX/scripts.")}</div>
        {:else if !installed.length}
          <div class="muted small empty-msg">{t("No BSX scripts found.")}</div>
        {:else}
          {#each installed as s}
            <div class="tree-row script-card" class:selected={folder === s.folder} title={s.folder}>
              <button class="script-main" onclick={() => openFolder(s.folder)}>
                <div class="row between">
                  <strong class="small truncate">{s.name}</strong>
                  {#if !s.enabled}
                    <span class="pill small plain">{t("Disabled")}</span>
                  {:else}
                    <span class="pill small {s.needs_approval ? 'warn' : s.changes || s.native ? 'ok' : 'plain'}">
                      {s.needs_approval ? t("Needs approval") : s.changes || s.native ? t("Approved") : `API ${s.lua_api}`}
                    </span>
                  {/if}
                </div>
                <span class="mono faint tiny">{s.id} · v{s.version}</span>
                {#each s.notes ?? [] as note}
                  <span class="tiny warn-txt">{note}</span>
                {/each}
              </button>
              <div class="mgr-actions row">
                <button class="head-chip" disabled={busy} onclick={(e) => toggleScriptEnabled(s, e)}>
                  {s.enabled ? t("Disable") : t("Enable")}
                </button>
                {#if s.changes || s.native || (s.missing_caps?.length ?? 0) > 0}
                  <button class="head-chip" class:on={s.needs_approval || (s.missing_caps?.length ?? 0) > 0} disabled={busy} onclick={(e) => toggleScriptApproval(s, e)}>
                    {!s.native && (s.missing_caps?.length ?? 0) > 0
                      ? t("Approve & Enable")
                      : s.needs_approval
                        ? t("Approve")
                        : t("Revoke")}
                  </button>
                {/if}
              </div>
            </div>
          {/each}
        {/if}
      </div>

      <div class="pane-head top-sep">
        <span>{t("Project files")}</span>
        <div class="row">
          <button class="icon-btn" title={t("New file")} onclick={() => (newFileOpen = !newFileOpen)} disabled={!folder}><Icon name="plus" size={13} /></button>
          <button class="icon-btn" title={t("Refresh")} onclick={refreshFiles} disabled={!folder}><Icon name="refresh" size={13} /></button>
        </div>
      </div>
      {#if folder}
        <div class="quick-editors">
          <button
            class="head-chip"
            class:on={activeRel?.toLowerCase() === "tweaks.json"}
            onclick={() => void openOrCreateTweaks()}
            title="tweaks.json"
          >{hasTweaksFile ? t("Tweaks") : `+ ${t("Tweaks")}`}</button>
          <button
            class="head-chip"
            class:on={activeRel?.toLowerCase() === "flow.json"}
            onclick={() => void openOrCreateFlow()}
            title="flow.json"
          >{hasFlowFile ? t("Visual Flow") : `+ ${t("Visual Flow")}`}</button>
          <button
            class="head-chip"
            onclick={openInUiDesigner}
            title={t("Open in UI Designer")}
          >{t("Open in UI Designer")}</button>
          <button
            class="head-chip"
            class:on={activeRel === "lib/kit.lua"}
            onclick={() => void installHelperKit()}
            title="lib/kit.lua"
          >{files.includes("lib/kit.lua") ? t("Helper Kit") : `+ ${t("Helper Kit")}`}</button>
        </div>
      {/if}
      {#if newFileOpen}
        <div class="new-file-row">
          <input bind:value={newFileName} placeholder="lib/helper.lua" onkeydown={(e) => e.key === "Enter" && createNewFile()} />
          <button class="small" onclick={createNewFile}>{t("Add")}</button>
        </div>
      {/if}
      <div class="tree-list grow">
        {#each files as f}
          <button class="file-row mono small" class:selected={activeRel === f} onclick={() => openFile(f)}>
            <Icon name="file" size={13} />
            <span class="truncate">{f}</span>
          </button>
        {/each}
      </div>
    </aside>

    <button type="button" class="pane-resizer" aria-label={t("Drag to resize")} title={t("Drag to resize")} onmousedown={startLeftResize} ondblclick={resetLeftWidth}></button>

    <section class="pane center">
      {#if tabs.length}
        <div class="tabbar">
          {#each tabs as tab}
            <div
              class="tab"
              class:active={tab.rel === activeRel}
              role="button"
              tabindex="0"
              onclick={() => {
                activeRel = tab.rel;
              }}
              onkeydown={(e) => {
                if (e.key === "Enter") {
                  activeRel = tab.rel;
                }
              }}
            >
              <span class="mono small">{tab.rel}</span>
              {#if tab.text !== tab.saved}<span class="dirty" title={t("Unsaved changes")}>●</span>{/if}
              <button class="x-btn" aria-label={t("Close")} onclick={(e) => closeTab(tab.rel, e)}><Icon name="x" size={11} /></button>
            </div>
          {/each}
          {#if formKind}
            <div class="tab-mode row">
              <button class="head-chip" class:on={editorMode === "code"} onclick={() => (editorMode = "code")}>{t("Code")}</button>
              <button class="head-chip" class:on={editorMode === "form"} onclick={() => (editorMode = "form")}>
                {t("Form")}
              </button>
            </div>
          {:else if folder && activeTab?.rel.toLowerCase() === "ui.json"}
            <div class="tab-mode row">
              <button class="head-chip on" onclick={openInUiDesigner}>
                {t("Open in UI Designer")}
              </button>
            </div>
          {/if}
        </div>
      {/if}

      <div class="editor-wrap">
        {#if activeTab && formKind === "manifest" && editorMode === "form"}
          <div class="form-pane">
            {#if parsedManifest.err}
              <div class="out-row"><span class="pill fail">{t("Invalid JSON")}</span><span class="small muted">{parsedManifest.err}</span></div>
            {:else if parsedManifest.obj}
              {@const m = parsedManifest.obj}
              <div class="form-grid">
                <label class="form-field">
                  <span class="tiny muted">{t("Name")}</span>
                  <input value={String(m.name ?? "")} oninput={(e) => updateManifestField((o) => (o.name = (e.currentTarget as HTMLInputElement).value))} />
                </label>
                <label class="form-field">
                  <span class="tiny muted">{t("Author")}</span>
                  <input value={String(m.author ?? "")} oninput={(e) => updateManifestField((o) => (o.author = (e.currentTarget as HTMLInputElement).value))} />
                </label>
                <label class="form-field">
                  <span class="tiny muted">{t("Version")}</span>
                  <input value={String(m.version ?? "1.0.0")} oninput={(e) => updateManifestField((o) => (o.version = (e.currentTarget as HTMLInputElement).value))} />
                </label>
                <label class="form-field">
                  <span class="tiny muted">{t("Lua API")}</span>
                  <select value={String(m.lua_api ?? 4)} onchange={(e) => updateManifestField((o) => (o.lua_api = Number((e.currentTarget as HTMLSelectElement).value)))}>
                    <option value="1">1 (Safe)</option>
                    <option value="2">2 (Hotkeys &amp; Key Events)</option>
                    <option value="3">3 (CoSave &amp; World Reads)</option>
                    <option value="4">4 (Overlay UI + Gameplay)</option>
                    <option value="5">5 (Player State, Input &amp; Presets)</option>
                    <option value="6">6 (Tables, Dyes &amp; Hooks)</option>
                    <option value="7">7 (Recipes, Companions, World &amp; Events)</option>
                    <option value="8">8 (Combat Overhaul, Buffs, Audio &amp; Render)</option>
                  </select>
                </label>
              </div>
              <div class="form-checks row">
                <span
                  class="pill small {m.native ? 'warn' : m.changes ? 'ok' : 'plain'}"
                  title={m.native
                    ? t("Native tier: FFI / cdal.rule / mem.write; manual SHA-256 INI approval")
                    : m.changes
                      ? t("Changes tier: modifies game state; 1-click player approval")
                      : t("Safe tier: reads and UI only; runs with no player approval")}
                >
                  {m.native ? t("Native tier") : m.changes ? t("Changes tier") : t("Safe tier")}
                </span>
                <label class="row tiny log-auto" title={t("Allow gameplay, stat, world, and tweaks writes (1-click player approval)")}>
                  <input type="checkbox" checked={!!m.changes} onchange={(e) => updateManifestField((o) => (o.changes = (e.currentTarget as HTMLInputElement).checked))} />
                  <span>changes ({t("Changes approval")})</span>
                </label>
                <label class="row tiny log-auto" title={t("Allow LuaJIT FFI, cdal.rule, and raw memory patches (manual INI approval)")}>
                  <input type="checkbox" checked={!!m.native} onchange={(e) => updateManifestField((o) => (o.native = (e.currentTarget as HTMLInputElement).checked))} />
                  <span>native ({t("FFI / Rules approval")})</span>
                </label>
                <label class="row tiny log-auto">
                  <input
                    type="checkbox"
                    checked={!!m.data_only}
                    onchange={(e) =>
                      updateManifestField((o) => {
                        o.data_only = (e.currentTarget as HTMLInputElement).checked;
                        if (o.data_only) o.changes = true;
                      })}
                  />
                  <span>data_only ({t("tweaks.json without main.lua")})</span>
                </label>
              </div>
              <div class="form-block">
                <span class="tiny muted">{t("Capabilities (uses)")}</span>
                <div class="chip-row">
                  {#each MANIFEST_USES as cap}
                    {@const has = Array.isArray(m.uses) && m.uses.includes(cap)}
                    <button
                      class="cat-chip mono"
                      class:on={has}
                      onclick={() => updateManifestField((o) => {
                        const arr = Array.isArray(o.uses) ? [...o.uses] : [];
                        o.uses = arr.includes(cap) ? arr.filter((x) => x !== cap) : [...arr, cap];
                      })}
                    >{cap}</button>
                  {/each}
                </div>
              </div>
              <div class="form-block">
                <span class="tiny muted">needs_ids ({Array.isArray(m.needs_ids) ? m.needs_ids.length : 0})</span>
                <div class="chip-row">
                  {#each Array.isArray(m.needs_ids) ? m.needs_ids : [] as idName}
                    <span class="id-chip mono tiny">
                      <span>{idName}</span>
                      <button class="x-btn" aria-label={t("Remove")} onclick={() => updateManifestField((o) => {
                        o.needs_ids = (Array.isArray(o.needs_ids) ? o.needs_ids : []).filter((x) => x !== idName);
                      })}><Icon name="x" size={11} /></button>
                    </span>
                  {/each}
                </div>
                <div class="row">
                  <input
                    class="mono small grow"
                    bind:value={manifestNewId}
                    placeholder="WorldSystem::sInstance"
                    onkeydown={(e) => {
                      if (e.key === "Enter" && manifestNewId.trim()) {
                        const val = manifestNewId.trim();
                        updateManifestField((o) => {
                          const arr = Array.isArray(o.needs_ids) ? [...o.needs_ids] : [];
                          if (!arr.includes(val)) arr.push(val);
                          o.needs_ids = arr;
                        });
                        manifestNewId = "";
                      }
                    }}
                  />
                  <button onclick={() => {
                    if (!manifestNewId.trim()) return;
                    const val = manifestNewId.trim();
                    updateManifestField((o) => {
                      const arr = Array.isArray(o.needs_ids) ? [...o.needs_ids] : [];
                      if (!arr.includes(val)) arr.push(val);
                      o.needs_ids = arr;
                    });
                    manifestNewId = "";
                  }}>{t("Add")}</button>
                </div>
              </div>
            {/if}
          </div>
        {:else if activeTab && formKind === "ini" && editorMode === "form"}
          <div class="form-pane">
            <div class="ini-table">
              {#each parsedIniRows as r}
                <div class="ini-row">
                  <span class="mono tiny muted ini-sec">[{r.section}]</span>
                  <span class="mono small ini-key">{r.key}</span>
                  <input class="mono small" value={r.value} oninput={(e) => updateIniRow(r.lineIdx, (e.currentTarget as HTMLInputElement).value)} />
                  <button class="icon-btn" title={t("Remove")} onclick={() => deleteIniRow(r.lineIdx)}><Icon name="trash" size={13} /></button>
                </div>
              {/each}
            </div>
            <div class="row wrap" style="margin-top: 8px">
              <input class="mono small ini-new-sec" bind:value={iniNewSection} placeholder="Main" />
              <input class="mono small ini-new-key" bind:value={iniNewKey} placeholder="Key" />
              <input class="mono small grow ini-new-val" bind:value={iniNewValue} placeholder="Value" onkeydown={(e) => e.key === "Enter" && addIniRow()} />
              <button onclick={addIniRow}>{t("Add setting")}</button>
            </div>
          </div>
        {:else if activeTab && formKind === "tweaks" && editorMode === "form"}
          <TweakEditor
            text={activeTab.text}
            onchange={(next) => (activeTab.text = next)}
            onSave={saveActive}
            liveConnected={!!devBridge?.connected}
            onLivePreview={previewTweaksLive}
            onRevertPreview={revertTweaksLive}
          />
        {:else if activeTab && formKind === "flow" && editorMode === "form"}
          <FlowBuilder
            text={activeTab.text}
            onchange={(next) => (activeTab.text = next)}
            onSyncGenerated={syncGeneratedFlow}
            liveConnected={!!devBridge?.connected}
          />
        {:else if activeTab}
          <CodeEditor
            bind:this={codeEditor}
            value={activeTab.text}
            docKey={`${folder ?? ""}:${activeTab.rel}`}
            rel={activeTab.rel}
            fontSize={store.editorFontSize}
            diagnostics={editorDiagnostics}
            onchange={(next) => (activeTab.text = next)}
            onSave={saveActive}
            onCursorChange={(ln, col) => {
              cursorLine = ln;
              cursorCol = col;
            }}
            onFontZoom={onEditorZoom}
          />
        {:else}
          <div class="empty-editor">
            <Icon name="code" size={28} />
            <p class="muted">{t("Select an installed script or open a Lua folder to start editing.")}</p>
            <div class="row wrap empty-actions">
              <button class="primary" onclick={() => openNewScript("tweak_pack")}>
                <Icon name="settings" size={14} />{t("New Tweak Pack")}
              </button>
              <button onclick={() => openNewScript("visual_flow")}>
                <Icon name="wand" size={14} />{t("New Visual Flow")}
              </button>
              <button onclick={() => openNewScript("custom_ui")}>
                <Icon name="star" size={14} />New Custom UI
              </button>
              <button onclick={() => openNewScript("gameplay")}>
                <Icon name="plus" size={14} />{t("New script")}
              </button>
              <button onclick={pickWorkspace}>
                <Icon name="folder" size={14} />{t("Open folder")}
              </button>
            </div>
          </div>
        {/if}
      </div>

      <div class="statusbar mono tiny">
        <span>{activeTab ? `Ln ${cursorLine}, Col ${cursorCol}` : t("No file open")}</span>
        <span>{anyDirty ? t("Unsaved changes") : t("All changes saved")}</span>
        {#if lastDeploy}
          <span class="ok-txt">{lastDeploy.script_id} · SHA {lastDeploy.sha256.slice(0, 12)}…</span>
        {/if}
        <div class="status-right row">
          <div class="step-ctrl" title={t("Script font size")}>
            <span class="faint">{t("Code")}</span>
            <button class="mini-btn" disabled={store.editorFontSize <= 9} onclick={() => store.setEditorFontSize(store.editorFontSize - 1)}>-</button>
            <span>{store.editorFontSize}px</span>
            <button class="mini-btn" disabled={store.editorFontSize >= 22} onclick={() => store.setEditorFontSize(store.editorFontSize + 1)}>+</button>
          </div>
          <div class="step-ctrl" title={t("App size")}>
            <span class="faint">{t("Zoom")}</span>
            <button class="mini-btn" disabled={store.uiScale <= 75} onclick={() => store.setUiScale(store.uiScale - 5)}>-</button>
            <span>{store.uiScale}%</span>
            <button class="mini-btn" disabled={store.uiScale >= 125} onclick={() => store.setUiScale(store.uiScale + 5)}>+</button>
          </div>
          <button class="link tiny" onclick={() => (showCheck = !showCheck)}>
            {showCheck ? t("Hide output") : t("Show output")}
          </button>
        </div>
      </div>

      {#if showCheck}
        <div class="output-wrap">
          <button type="button" class="output-resizer" aria-label={t("Drag to resize")} title={t("Drag to resize")} onmousedown={startOutputResize}></button>
          <div class="output-bar">
            <button class="head-chip" class:on={outputTab === "check"} onclick={() => (outputTab = "check")}>
              {t("Check output")}
              {#if preflight && preflight.missing_count > 0}
                <span class="pill warn tab-badge">{preflight.missing_count}</span>
              {/if}
            </button>
            <button class="head-chip" class:on={outputTab === "offline"} onclick={() => (outputTab = "offline")}>
              {t("Offline run")}
              {#if offlineResult}
                <span class="pill tab-badge {offlineResult.ok ? 'ok' : 'fail'}">{offlineResult.ok ? t("Pass") : t("Fail")}</span>
              {/if}
            </button>
            <button class="head-chip" class:on={outputTab === "log"} onclick={() => (outputTab = "log")}>
              {t("Live log")}
              {#if liveLogCounts.errors > 0}
                <span class="pill fail tab-badge">{liveLogCounts.errors}</span>
              {:else if liveLogCounts.warns > 0}
                <span class="pill warn tab-badge">{liveLogCounts.warns}</span>
              {/if}
            </button>
            <button class="head-chip" class:on={outputTab === "console"} onclick={() => (outputTab = "console")}>
              {t("Game Console")}
              <span class="pill tab-badge {devBridge?.connected ? 'ok' : 'plain'}">
                {devBridge?.connected ? t("Live") : t("Offline")}
              </span>
            </button>
            {#if outputTab === "log"}
              <input class="log-filter" bind:value={liveLogFilter} placeholder={t("Filter log…")} />
              <button class="head-chip" onclick={() => (liveLogPaused = !liveLogPaused)}>
                {liveLogPaused ? t("Resume") : t("Pause")}
              </button>
              <label class="row tiny muted log-auto">
                <input type="checkbox" bind:checked={liveLogAutoScroll} />{t("Auto-scroll")}
              </label>
              <button class="head-chip" onclick={() => (clearedTailSnap = [...rawLogLines])}>{t("Clear")}</button>
            {:else if outputTab === "console"}
              <button class="head-chip" onclick={() => (replLog = [])}>{t("Clear")}</button>
            {/if}
            <button class="head-chip output-expand" onclick={() => (outputExpanded = !outputExpanded)}>
              {outputExpanded ? t("Restore") : t("Expand")}
            </button>
          </div>
          {#if outputTab === "check"}
            <div class="output" style={outputExpanded ? "height: clamp(160px, 48vh, 520px)" : `height: ${effectiveOutputPx}px`}>
              {#if preflight && preflight.missing_count > 0}
                <div class="out-row">
                  <span class="pill warn">INI</span>
                  <span class="small">
                    <strong>{t("Enable missing BSX INI settings:")}</strong>
                    {preflight.items.filter((i) => !i.ok).map((i) => `${i.key}=${i.wanted}`).join(", ")}
                  </span>
                  <button class="head-chip on" disabled={busy} onclick={enableMissingPreflight}>{t("Enable required")}</button>
                </div>
              {/if}
              {#if lastDeploy}
                <div class="out-row ok">
                  <strong>{t("Deployed and approved {id}", { id: lastDeploy.script_id })}</strong>
                  <span class="mono small muted">{lastDeploy.target_folder} ({lastDeploy.files_copied} files)</span>
                </div>
              {/if}
              {#if checkReport}
                <div class="out-row">
                  <strong>{t("Check")}: {checkReport.verdict}</strong>
                  <span class="muted small">{checkReport.mod_page_line}</span>
                </div>
                {#each checkReport.items as item}
                  <div class="out-row">
                    <span class="pill {item.state}">{item.state}</span>
                    <span class="small"><strong>{item.title}</strong>: {item.detail}</span>
                    {#each item.at as loc}
                      <button class="loc-link mono tiny" onclick={() => jumpToLoc(loc)}>{loc}</button>
                    {/each}
                    {#if hasQuickFix(item)}
                      <button class="head-chip on" onclick={() => applyQuickFix(item)}>{t("Quick fix")}</button>
                    {/if}
                  </div>
                {/each}
              {:else if !lastDeploy}
                <div class="muted small">{t("Run Check or Deploy & Approve to see results.")}</div>
              {/if}
            </div>
          {:else if outputTab === "offline"}
            <div class="output" style={outputExpanded ? "height: clamp(160px, 48vh, 520px)" : `height: ${effectiveOutputPx}px`}>
              {#if !offlineResult}
                <div class="muted small">{t("Click Test Offline to run this script in the simulated world.")}</div>
              {:else}
                <div class="out-row">
                  <span class="pill {offlineResult.ok ? 'ok' : 'fail'}">{offlineResult.ok ? t("Pass") : t("Fail")}</span>
                  <span class="mono small">exit={offlineResult.exit_code} · {offlineResult.duration_ms}ms</span>
                  {#each offlineResult.scripts as sc}
                    <span class="pill small {sc.state.startsWith('on') ? 'ok' : 'fail'}">{sc.folder}: {sc.state}</span>
                  {/each}
                  {#each offlineResult.panels as p}
                    <span class="pill info small">{p.title} ({p.widgets}/{p.max_widgets})</span>
                  {/each}
                </div>
                {#each offlineResult.lines as line}
                  {@const lk = logLineKind(line)}
                  <div class="log-line mono tiny" class:err={lk === "err"} class:warn={lk === "warn"}>
                    {#each splitLogLocs(line) as part}
                      {#if part.loc}
                        <button class="loc-link mono tiny" onclick={() => jumpToLoc(part.loc!)}>{part.text}</button>
                      {:else}
                        <span>{part.text}</span>
                      {/if}
                    {/each}
                  </div>
                {/each}
              {/if}
            </div>
          {:else if outputTab === "log"}
            <div class="output mono tiny" bind:this={liveLogEl} style={outputExpanded ? "height: clamp(160px, 48vh, 520px)" : `height: ${effectiveOutputPx}px`}>
              {#if !store.game}
                <div class="muted small">{t("Set the game's bin64 folder in Set up first.")}</div>
              {:else if liveLogErr}
                <div class="muted small">{liveLogErr}</div>
              {:else if !liveLogLines.length}
                <div class="muted small">{t("No log lines yet.")}</div>
              {:else}
                {#each liveLogLines as line}
                  {@const lk = logLineKind(line)}
                  <div class="log-line" class:err={lk === "err"} class:warn={lk === "warn"}>
                    {#each splitLogLocs(line) as part}
                      {#if part.loc}
                        <button class="loc-link mono tiny" onclick={() => jumpToLoc(part.loc!)}>{part.text}</button>
                      {:else}
                        <span>{part.text}</span>
                      {/if}
                    {/each}
                  </div>
                {/each}
              {/if}
            </div>
          {:else}
            <div class="repl-wrap" style={outputExpanded ? "height: clamp(160px, 48vh, 520px)" : `height: ${effectiveOutputPx}px`}>
              <div class="repl-status row tiny muted">
                {#if devBridge?.connected}
                  <span class="pill ok">{t("Connected")}</span>
                  <span>{t("Build")}: <strong class="mono">{devBridge.build || "unknown"}</strong> · {t("{count} script(s) loaded", { count: devBridge.scripts.length })}</span>
                {:else}
                  <span class="pill plain">{t("Offline")}</span>
                  <span>{devBridge?.error ?? t("Launch the game with [Lua] DevMode=1 in BSX.Lua.dll.ini.")}</span>
                  {#if store.game}
                    <button class="head-chip" onclick={enableDevModeFromConsole}>{t("Enable DevMode=1")}</button>
                  {/if}
                {/if}
              </div>
              <div class="output mono tiny repl-log" bind:this={replLogEl}>
                {#if !replLog.length}
                  <div class="muted small">{t("Try an expression like =40 + 2, a command like :list or :reload <folder>, or print(game.time()).")}</div>
                {:else}
                  {#each replLog as entry (entry.id)}
                    <div class="log-line repl-{entry.kind}">{entry.text}</div>
                  {/each}
                {/if}
              </div>
              <div class="repl-input-row">
                <span class="mono muted repl-prompt">&gt;</span>
                <input
                  class="mono tiny repl-input"
                  bind:value={replInput}
                  onkeydown={replKeydown}
                  placeholder={t("Lua code, =expr, or :list / :reload <folder>")}
                  disabled={replBusy}
                />
                <button class="small primary" onclick={runRepl} disabled={replBusy || !replInput.trim()}>
                  {t("Run")}
                </button>
              </div>
            </div>
          {/if}
        </div>
      {/if}
    </section>

    {#if showRef}
      <aside class="pane right">
        <div class="pane-head">
          <div class="row right-tabs">
            <button class="head-chip" class:on={rightTab === "api"} onclick={() => (rightTab = "api")}>{t("API Reference")}</button>
            <button class="head-chip" class:on={rightTab === "ids"} onclick={() => (rightTab = "ids")}>{t("CDAL IDs")}</button>
          </div>
          <div class="row">
            <button class="head-chip" class:on={refWide} onclick={() => (refWide = !refWide)}>{t("Wide")}</button>
            <button class="icon-btn" title={t("Hide")} onclick={() => (showRef = false)}><Icon name="x" size={13} /></button>
          </div>
        </div>
        {#if rightTab === "api"}
          <ApiReferencePanel
            snippets={SNIPPETS}
            groupLabels={GROUP_LABELS}
            activeTab={!!activeTab}
            hasProject={!!folder}
            onInsert={(code) => insertSnippet(code)}
            onApplyRequires={applyApiRequiresToManifest}
          />
        {:else}
          <div class="ref-search">
            <input
              bind:value={idQuery}
              placeholder={t("Search all CDAL IDs…")}
              oninput={scheduleIdSearch}
            />
            <div class="cat-row">
              {#each ["all", "function", "code", "data", "offset"] as k}
                <button
                  class="cat-chip"
                  class:on={idKind === k}
                  onclick={() => {
                    idKind = k;
                    void runIdSearch();
                  }}
                >{k === "all" ? t("All") : k}</button>
              {/each}
              <span class="faint tiny" style="margin-left: auto">{idTotal}</span>
            </div>
          </div>
          <div class="ref-list">
            {#if idSearching}
              <div class="muted small">{t("Searching catalog…")}</div>
            {:else if !idRows.length}
              <div class="muted small">{t("No matching CDAL IDs.")}</div>
            {:else}
              {#each idRows as row}
                <div class="snip-card">
                  <div class="snip-head">
                    <strong class="mono snip-title">{row.name}</strong>
                    <div class="snip-actions">
                      <button
                        class="small"
                        title={t("Insert ID name at cursor")}
                        onclick={() => insertSnippet(`"${row.name}"`)}
                        disabled={!activeTab}
                      >{t("Insert")}</button>
                      <button
                        class="small"
                        title={t("Add to script.json needs_ids")}
                        onclick={() => void addIdsToManifest([row.name], !!activeTab)}
                        disabled={!folder}
                      >+ needs_ids</button>
                    </div>
                  </div>
                  <div class="row tiny muted">
                    <span class="mono">#{row.id}</span>
                    <span>{row.kind}</span>
                    <span class="pill small {row.status === 'verified' ? 'ok' : row.status === 'resolved' ? 'info' : 'warn'}">{row.status ?? "none"}</span>
                  </div>
                  <div class="small muted">{row.summary}</div>
                </div>
              {/each}
            {/if}
          </div>
        {/if}
      </aside>
    {/if}
  </div>
</div>

<NewScriptModal
  open={newScriptOpen}
  initialTemplate={newScriptInitialTpl}
  {galleryExamples}
  gameDir={store.game}
  {busy}
  onClose={() => (newScriptOpen = false)}
  onCreate={createNewScript}
/>

<LuaAiModal
  open={aiModalOpen}
  {folder}
  onClose={() => (aiModalOpen = false)}
  onLaunched={async () => {
    await refreshFiles();
  }}
/>

{#if exportModalOpen}
  <div class="modal-backdrop" role="presentation" onclick={() => (exportModalOpen = false)}>
    <div class="modal card" role="dialog" aria-modal="true" tabindex="-1" onclick={(e) => e.stopPropagation()} onkeydown={(e) => e.key === "Escape" && (exportModalOpen = false)}>
      <div class="row between">
        <h3>{t("Export Nexus / Mod Manager .zip")}</h3>
        <button class="ghost" onclick={() => (exportModalOpen = false)}><Icon name="x" size={14} /></button>
      </div>
      <div class="col gap8">
        <span class="small muted">{t("Archive layout")}</span>
        <div class="seg">
          <button class:on={exportLayout === "bin64_root"} onclick={() => (exportLayout = "bin64_root")}>
            {t("Vortex / MO2 (bin64/BSX/scripts/…)")}
          </button>
          <button class:on={exportLayout === "bsx_scripts"} onclick={() => (exportLayout = "bsx_scripts")}>
            {t("Manual (BSX/scripts/…)")}
          </button>
        </div>
      </div>
      {#if lastExport}
        <div class="out-row ok">
          <span class="pill ok">{lastExport.files_packed} {t("files")}</span>
          <span class="mono tiny truncate">{lastExport.zip_path}</span>
        </div>
        {#if lastExport.warnings.length}
          <div class="export-warns">
            {#each lastExport.warnings as w}
              <div class="tiny warn-txt">{w}</div>
            {/each}
          </div>
        {/if}
        <div class="row wrap-row">
          <CopyButton text={lastExport.nexus_bbcode} label={t("Copy Nexus BBCode")} />
          <CopyButton text={lastExport.nexus_markdown} label={t("Copy Nexus Markdown")} />
          <CopyButton text={lastExport.enroll_command} label={t("Copy Enroll Command")} />
        </div>
        <textarea class="mono tiny export-preview" readonly value={lastExport.nexus_markdown}></textarea>
      {/if}
      <div class="row between">
        <span class="tiny muted">{t("Includes INSTALL.txt and excludes data/ & *.tmp")}</span>
        <div class="row">
          <button onclick={() => (exportModalOpen = false)}>{t("Close")}</button>
          <button class="primary" onclick={runExportZip} disabled={busy}>
            <Icon name="ship" size={14} />{lastExport ? t("Build again…") : t("Choose .zip & Export…")}
          </button>
        </div>
      </div>
    </div>
  </div>
{/if}

<style>
  .workbench { display: flex; flex-direction: column; height: 100%; min-height: 0; min-width: 0; container-type: inline-size; }
  .toolbar {
    display: flex; align-items: center; gap: 10px; padding: 8px 14px;
    border-bottom: 1px solid var(--line); background: var(--side); flex-wrap: wrap;
  }
  .toolbar-actions { gap: 6px; }
  .quick-editors {
    display: flex; flex-wrap: wrap; gap: 6px; padding: 6px 8px;
    border-bottom: 1px solid var(--line); background: var(--surface);
  }
  .path-pill { max-width: min(360px, 100%); min-width: 0; overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .panes {
    display: grid; grid-template-columns: min(var(--left-pane-w, 290px), 34cqi) 5px minmax(0, 1fr) clamp(300px, 30cqi, 380px);
    flex: 1; min-height: 0; position: relative;
  }
  .panes.ref-wide { grid-template-columns: min(var(--left-pane-w, 290px), 32cqi) 5px minmax(0, 1fr) clamp(360px, 40cqi, 520px); }
  .panes.ref-hidden { grid-template-columns: min(var(--left-pane-w, 290px), 45cqi) 5px minmax(0, 1fr); }
  @container (max-width: 900px) {
    .panes, .panes.ref-wide, .panes.ref-hidden {
      grid-template-columns: min(var(--left-pane-w, 230px), 36cqi) 5px minmax(0, 1fr);
    }
    .right {
      position: absolute; right: 0; top: 0; bottom: 0;
      width: min(380px, 86cqi); z-index: 25;
      box-shadow: -8px 0 24px rgba(0, 0, 0, 0.28);
    }
    .panes.ref-wide .right { width: min(480px, 92cqi); }
  }
  .pane { display: flex; flex-direction: column; min-height: 0; min-width: 0; }
  .left { background: var(--side); }
  .pane-resizer {
    all: unset; display: block; width: 5px; height: 100%;
    cursor: ew-resize; background: transparent;
    border-left: 1px solid var(--line); transition: background .12s, border-color .12s;
  }
  .pane-resizer:hover { background: var(--sel); border-left-color: var(--accent); }
  .right { border-left: 1px solid var(--line); background: var(--side); }
  .pane-head {
    display: flex; align-items: center; justify-content: space-between; gap: 6px;
    padding: 7px 10px; font-size: 11.5px; font-weight: 600; text-transform: uppercase;
    letter-spacing: .05em; color: var(--muted); border-bottom: 1px solid var(--line);
  }
  .pane-head > span { white-space: nowrap; overflow: hidden; text-overflow: ellipsis; }
  .head-chip {
    all: unset; cursor: pointer; font-size: 10.5px; text-transform: none; letter-spacing: 0;
    padding: 1px 7px; border-radius: var(--radius-sm); border: 1px solid var(--line2); color: var(--muted);
    white-space: nowrap;
  }
  .head-chip:hover { color: var(--text); background: var(--surface); }
  .head-chip.on { background: var(--sel); color: var(--text); border-color: var(--accent); }
  .top-sep { border-top: 1px solid var(--line); }
  .icon-btn { all: unset; cursor: pointer; padding: 3px; border-radius: var(--radius-sm); color: var(--muted); display: inline-grid; }
  .icon-btn:hover { background: var(--sel); color: var(--text); }
  .tree-list { overflow: auto; max-height: 44%; padding: 4px; display: flex; flex-direction: column; gap: 2px; }
  .tree-list.grow { max-height: none; flex: 1; }
  .tree-row, .file-row {
    all: unset; cursor: pointer; display: flex; flex-direction: column; gap: 2px;
    padding: 5px 8px; border-radius: var(--radius-sm); color: var(--text);
  }
  .script-card { cursor: default; gap: 5px; }
  .script-main {
    all: unset; cursor: pointer; display: flex; flex-direction: column; gap: 2px; width: 100%; min-width: 0;
  }
  .script-main .row.between { min-width: 0; gap: 6px; }
  .script-main strong { min-width: 0; }
  .mgr-actions { gap: 4px; flex-wrap: wrap; }
  .file-row { flex-direction: row; align-items: center; gap: 6px; }
  .tree-row:hover, .file-row:hover { background: var(--surface); }
  .tree-row.selected, .file-row.selected { background: var(--sel); border-left: 2px solid var(--accent); padding-left: 6px; }
  .new-file-row { display: flex; gap: 4px; padding: 6px; border-bottom: 1px solid var(--line); }
  .tabbar { display: flex; overflow-x: auto; border-bottom: 1px solid var(--line); background: var(--side); }
  .tab {
    display: flex; align-items: center; gap: 6px; padding: 6px 10px; flex: none; white-space: nowrap;
    border-right: 1px solid var(--line); cursor: pointer; user-select: none;
  }
  .tab.active { background: var(--bg); border-bottom: 2px solid var(--accent); }
  .dirty { color: var(--warn); font-size: 10px; }
  .x-btn { all: unset; cursor: pointer; color: var(--muted); display: inline-grid; padding: 2px; }
  .x-btn:hover { color: var(--text); }
  .editor-wrap { display: flex; flex: 1; min-height: 0; position: relative; background: var(--bg); overflow: hidden; }
  .empty-editor { flex: 1; display: grid; place-content: center; justify-items: center; gap: 10px; padding: 20px; text-align: center; }
  .empty-actions { justify-content: center; gap: 8px; }
  .statusbar {
    display: flex; align-items: center; gap: 12px; padding: 4px 12px; flex-wrap: wrap; min-width: 0;
    border-top: 1px solid var(--line); background: var(--side); color: var(--muted);
  }
  .status-right { margin-left: auto; gap: 10px; flex-wrap: wrap; min-width: 0; }
  .step-ctrl { display: inline-flex; align-items: center; gap: 4px; }
  .mini-btn {
    padding: 0 6px; min-height: 18px; font-size: 11px; line-height: 1;
  }
  .output-wrap { border-top: 1px solid var(--line); background: var(--side); display: flex; flex-direction: column; }
  .output-resizer {
    all: unset; display: block; width: 100%;
    height: 5px; cursor: ns-resize; background: transparent;
    border-bottom: 1px solid transparent; transition: background .12s;
  }
  .output-resizer:hover { background: var(--sel); border-bottom-color: var(--accent); }
  .output-bar {
    display: flex; align-items: center; gap: 6px; padding: 4px 12px;
    border-bottom: 1px solid var(--line); flex-wrap: wrap;
  }
  .output-expand { margin-left: auto; }
  .log-filter { width: min(170px, 100%); min-height: 22px; padding: 1px 7px; font-size: 11.5px; }
  .log-auto { gap: 4px; cursor: pointer; }
  .log-auto input { width: auto; min-height: 0; }
  .output {
    min-height: 110px; overflow: auto; background: var(--side); padding: 6px 12px; display: grid; gap: 4px; align-content: start;
  }
  .wrap-row { flex-wrap: wrap; gap: 6px; align-items: center; }
  .out-row { display: flex; align-items: baseline; gap: 8px; flex-wrap: wrap; }
  .loc-link {
    padding: 0 5px; min-height: 18px; font-size: 11px; border: 1px solid var(--line2);
    background: var(--surface); color: var(--text);
  }
  .log-line { white-space: pre-wrap; word-break: break-word; line-height: 1.4; }
  .log-line.err { color: #f87171; }
  .log-line.warn { color: #fbbf24; }
  .repl-wrap { display: flex; flex-direction: column; min-height: 110px; background: var(--side); }
  .repl-status { padding: 4px 12px; gap: 8px; border-bottom: 1px solid var(--line); }
  .repl-log { flex: 1; min-height: 0; }
  .repl-cmd { color: var(--accent); font-weight: 600; }
  .repl-out { color: var(--text); }
  .repl-err { color: #f87171; }
  .repl-input-row { display: flex; align-items: center; gap: 6px; padding: 5px 12px; border-top: 1px solid var(--line); background: var(--bg); }
  .repl-prompt { font-weight: 700; }
  .repl-input { flex: 1; min-width: 0; }
  .tab-badge { margin-left: 5px; font-size: 9.5px; padding: 0 5px; min-height: 15px; line-height: 15px; }
  .ref-search { padding: 8px 10px; border-bottom: 1px solid var(--line); display: grid; gap: 8px; }
  .cat-row { display: flex; flex-wrap: wrap; gap: 4px; }
  .cat-chip {
    min-height: 20px; padding: 1px 7px; font-size: 11px;
    border: 1px solid var(--line2); background: var(--bg); color: var(--muted);
  }
  .cat-chip.on { background: var(--sel); color: var(--text); border-color: var(--accent); }
  .ref-list { overflow: auto; flex: 1; padding: 10px; display: flex; flex-direction: column; gap: 10px; }
  .snip-card {
    border: 1px solid var(--line); border-radius: var(--radius);
    background: var(--bg); padding: 10px 12px; display: grid; grid-template-columns: minmax(0, 1fr); gap: 6px; min-width: 0;
  }
  .snip-head { display: flex; align-items: flex-start; justify-content: space-between; gap: 8px; flex-wrap: wrap; }
  .snip-title { font-size: 12px; color: var(--text); overflow-wrap: anywhere; flex: 1 1 140px; min-width: 0; }
  .snip-actions { display: flex; gap: 4px; flex: none; }
  .between { justify-content: space-between; width: 100%; }
  .truncate { overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .tiny { font-size: 11px; }
  .ok-txt { color: var(--ok); }
  .empty-msg { padding: 8px; }
  .tab-mode { margin-left: auto; padding: 0 8px; flex: none; }
  .form-pane { flex: 1; overflow: auto; padding: 14px 18px; display: flex; flex-direction: column; gap: 14px; min-width: 0; }
  .form-grid { display: grid; grid-template-columns: repeat(auto-fit, minmax(min(220px, 100%), 1fr)); gap: 10px; }
  .form-field { display: grid; gap: 4px; min-width: 0; }
  .form-checks { gap: 18px; flex-wrap: wrap; }
  .form-block { display: grid; gap: 6px; }
  .chip-row { display: flex; flex-wrap: wrap; gap: 6px; }
  .id-chip {
    display: inline-flex; align-items: center; gap: 4px; padding: 2px 7px;
    border: 1px solid var(--line2); border-radius: var(--radius-sm); background: var(--surface);
  }
  .ini-table { display: grid; gap: 6px; }
  .ini-row { display: grid; grid-template-columns: minmax(76px, 120px) minmax(96px, 160px) minmax(120px, 1fr) auto; align-items: center; gap: 8px; }
  .ini-new-sec { flex: 0 1 130px; min-width: 90px; width: auto; }
  .ini-new-key { flex: 0 1 150px; min-width: 90px; width: auto; }
  .ini-new-val { min-width: 140px; }
  .ini-sec, .ini-key { overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .right-tabs { gap: 4px; }
  .modal-backdrop {
    position: fixed; inset: 0; background: rgba(0, 0, 0, .55); z-index: 80;
    display: grid; place-items: center; padding: 24px;
  }
  .modal { width: min(620px, 100%); max-height: calc(100vh - 48px); overflow: auto; display: grid; gap: 12px; padding: 16px 18px; }
  .modal .row.between { flex-wrap: wrap; gap: 8px; }
  .modal h3 { margin: 0; font-size: 15px; }
  .col { display: grid; }
  .gap8 { gap: 6px; }
  .export-warns { display: grid; gap: 3px; max-height: 110px; overflow: auto; padding: 6px 8px; background: var(--surface); border: 1px solid var(--warn); border-radius: var(--radius-sm); }
  .warn-txt { color: var(--warn); }
  .export-preview { width: 100%; height: 110px; resize: vertical; background: var(--surface); color: var(--text); border: 1px solid var(--line); border-radius: var(--radius-sm); padding: 8px; }
</style>
