<script lang="ts">
  import CopyButton from "./CopyButton.svelte";
  import Icon from "./Icon.svelte";
  import LiveGamePicker, { type PickerTable } from "./LiveGamePicker.svelte";
  import { api, type TableRowHit } from "./api";
  import { highlightLua } from "./highlight";
  import {
    GAMEPLAY_KEYS_META,
    HOOK_CHANNEL_LIST,
    HUD_METRIC_OPTIONS,
    RAGDOLL_PRESET_OPTIONS,
    WEATHER_PRESET_OPTIONS,
    defaultFlowDocument,
    parseFlowDocument,
    sanitizeIdent,
    type FlowAction,
    type FlowCondition,
    type FlowDocument,
    type FlowRule,
    type FlowTrigger,
    type HudElement,
    type HudMetric,
    type McmControl,
    type WeatherPresetKey,
  } from "./flow_schema";
  import { compileFlow } from "./flow_codegen";
  import { t } from "./i18n.svelte";

  interface Props {
    text: string;
    liveConnected?: boolean;
    onchange: (next: string) => void;
    onSyncGenerated?: ((payload: {
      flowJson: string;
      mainLua: string;
      uses: string[];
      changes: boolean;
      lua_api: number;
    }) => Promise<void> | void) | null;
  }

  let { text, liveConnected = false, onchange, onSyncGenerated = null }: Props = $props();

  let busy = $state(false);
  let showPreview = $state(true);
  let pickerOpen = $state(false);
  let pickerTable = $state<PickerTable>("items");
  let pickerTitle = $state("");
  let pickerOnSelect = $state<(hit: TableRowHit) => void>(() => {});
  let tpBusy = $state(false);
  let dragHudIdx = $state<number | null>(null);
  let hudCanvasEl = $state<HTMLDivElement | null>(null);

  const parsed = $derived.by(() => parseFlowDocument(text));
  const compiled = $derived.by(() => (parsed.doc ? compileFlow(parsed.doc) : null));

  function openPicker(table: PickerTable, title: string, onSelect: (hit: TableRowHit) => void) {
    pickerTable = table;
    pickerTitle = title;
    pickerOnSelect = onSelect;
    pickerOpen = true;
  }

  async function fillCurrentCoords(ri: number, ai: number) {
    if (tpBusy) return;
    tpBusy = true;
    try {
      const insp = await api.devBridgeInspect();
      const ps = insp.player_state;
      if (insp.connected && insp.ok && ps && ps.x != null && ps.y != null && ps.z != null) {
        commit((d) => {
          const a = d.rules[ri].actions[ai];
          if (a.kind === "teleport") {
            a.x = Math.round(ps.x! * 100) / 100;
            a.y = Math.round(ps.y! * 100) / 100;
            a.z = Math.round(ps.z! * 100) / 100;
            if (ps.yaw_deg != null) a.yaw_deg = Math.round(ps.yaw_deg * 10) / 10;
          }
        });
      }
    } finally {
      tpBusy = false;
    }
  }

  function startHudDrag(idx: number, e: PointerEvent) {
    dragHudIdx = idx;
    (e.currentTarget as HTMLElement).setPointerCapture(e.pointerId);
  }

  function moveHudDrag(e: PointerEvent) {
    if (dragHudIdx === null || !hudCanvasEl) return;
    const rect = hudCanvasEl.getBoundingClientRect();
    if (rect.width <= 0 || rect.height <= 0) return;
    const x = Math.max(0, Math.min(92, ((e.clientX - rect.left) / rect.width) * 100));
    const y = Math.max(0, Math.min(92, ((e.clientY - rect.top) / rect.height) * 100));
    const targetIdx = dragHudIdx;
    commit((d) => {
      if (d.hud_elements?.[targetIdx]) {
        d.hud_elements[targetIdx].x_pct = Math.round(x * 10) / 10;
        d.hud_elements[targetIdx].y_pct = Math.round(y * 10) / 10;
      }
    });
  }

  function endHudDrag() {
    dragHudIdx = null;
  }

  function addHudElement() {
    commit((doc) => {
      if (!Array.isArray(doc.hud_elements)) doc.hud_elements = [];
      const idx = doc.hud_elements.length + 1;
      const metrics: HudMetric[] = ["hp", "stamina", "fps", "coords", "time", "target"];
      const metric = metrics[(idx - 1) % metrics.length];
      const meta = HUD_METRIC_OPTIONS.find((m) => m.value === metric);
      doc.hud_elements.push({
        id: `hud_${idx}`,
        label: meta?.label ?? `HUD ${idx}`,
        metric,
        x_pct: 3,
        y_pct: Math.min(85, 6 + (idx - 1) * 7),
        color: "#F8FAFC",
        scale: 1.0,
        bg: true,
      });
    });
  }

  function removeHudElement(idx: number) {
    commit((doc) => {
      doc.hud_elements?.splice(idx, 1);
    });
  }

  function commit(mutator: (doc: FlowDocument) => void) {
    const base = parsed.doc ? JSON.parse(JSON.stringify(parsed.doc)) as FlowDocument : defaultFlowDocument();
    mutator(base);
    onchange(JSON.stringify(base, null, 2) + "\n");
  }

  function addMcmControl(kind: McmControl["kind"]) {
    commit((doc) => {
      const idx = doc.mcm_controls.length + 1;
      const ctrl: McmControl =
        kind === "checkbox"
          ? { id: `opt_${idx}`, kind: "checkbox", label: `Option ${idx}`, default_bool: true }
          : kind === "slider"
            ? { id: `val_${idx}`, kind: "slider", label: `Multiplier ${idx}`, default_num: 1.5, min: 0.1, max: 5.0, step: 0.1 }
            : kind === "button"
              ? { id: `btn_${idx}`, kind: "button", label: `Trigger ${idx}` }
              : kind === "hotkey"
                ? { id: `hk_${idx}`, kind: "hotkey", label: `Hotkey ${idx}`, default_hotkey: "f8" }
                : { id: `readout_${idx}`, kind: "live_readout", label: `HP`, metric: "hp" };
      doc.mcm_controls.push(ctrl);
    });
  }

  function removeMcmControl(idx: number) {
    commit((doc) => {
      doc.mcm_controls.splice(idx, 1);
    });
  }

  function addRule() {
    commit((doc) => {
      const idx = doc.rules.length + 1;
      doc.rules.push({
        id: `rule_${Date.now()}_${idx}`,
        name: `Rule ${idx}`,
        enabled: true,
        trigger: { kind: "on_world_ready" },
        conditions: [],
        actions: [{ kind: "log_message", message: `Rule ${idx} triggered` }],
      });
    });
  }

  function removeRule(idx: number) {
    commit((doc) => {
      doc.rules.splice(idx, 1);
    });
  }

  function defaultTrigger(kind: FlowTrigger["kind"], doc: FlowDocument): FlowTrigger {
    switch (kind) {
      case "on_world_ready": return { kind: "on_world_ready" };
      case "on_frame_interval": return { kind: "on_frame_interval", interval_ms: 500 };
      case "on_hotkey": return { kind: "on_hotkey", hotkey: "f7" };
      case "on_button": {
        const firstBtn = doc.mcm_controls.find((c) => c.kind === "button");
        return { kind: "on_button", control_id: firstBtn?.id ?? "btn_1" };
      }
      case "on_mcm_hotkey": {
        const firstHk = doc.mcm_controls.find((c) => c.kind === "hotkey");
        return { kind: "on_mcm_hotkey", control_id: firstHk?.id ?? "hk_1" };
      }
      case "on_battle_start": return { kind: "on_battle_start" };
      case "on_battle_end": return { kind: "on_battle_end" };
      case "on_equip_change": return { kind: "on_equip_change" };
      case "on_save_load": return { kind: "on_save_load" };
      case "on_fishing_result": return { kind: "on_fishing_result" };
      case "on_loot_pickup": return { kind: "on_loot_pickup" };
      case "on_skill_learned": return { kind: "on_skill_learned" };
      case "on_pet_summoned": return { kind: "on_pet_summoned" };
      case "on_quest_dialogue": return { kind: "on_quest_dialogue" };
      case "on_journal_unlocked": return { kind: "on_journal_unlocked" };
      case "on_minigame_record": return { kind: "on_minigame_record" };
      case "on_boss_rush_event": return { kind: "on_boss_rush_event" };
      case "weapon_draw": return { kind: "weapon_draw", state: "drawn" };
      case "on_mount_changed": return { kind };
      case "on_grab_changed": return { kind };
      case "on_attack_hit": return { kind: "on_attack_hit" };
      case "on_kill": return { kind: "on_kill" };
      case "on_just_action": return { kind: "on_just_action" };
      case "on_groggy_changed": return { kind: "on_groggy_changed" };
      case "on_buff_applied": return { kind: "on_buff_applied" };
      case "on_buff_removed": return { kind: "on_buff_removed" };
      case "on_interaction_request":
      case "on_interaction_received":
      case "on_interaction_result": return { kind };
      case "on_hook": return { kind: "on_hook", channel: "on_move_speed", mult: 1.35, add: 0, priority: 0 };
    }
  }

  function numOr(raw: string, fallback: number): number {
    if (raw.trim() === "") return fallback;
    const n = Number(raw);
    return Number.isFinite(n) ? n : fallback;
  }

  function defaultCondition(kind: FlowCondition["kind"], doc: FlowDocument): FlowCondition {
    switch (kind) {
      case "in_battle": return { kind: "in_battle", expected: false };
      case "weapon_out": return { kind: "weapon_out", expected: true };
      case "in_cc_state": return { kind: "in_cc_state", expected: false };
      case "weight_level_gte": return { kind: "weight_level_gte", level: 1 };
      case "in_town": return { kind: "in_town", expected: true };
      case "in_safe_zone": return { kind: "in_safe_zone", expected: true };
      case "world_map_open": return { kind: "world_map_open", expected: false };
      case "main_menu_open": return { kind: "main_menu_open", expected: false };
      case "menu_open": return { kind: "menu_open", expected: false };
      case "time_between": return { kind: "time_between", start_hour: 18, end_hour: 6 };
      case "mcm_bool": {
        const firstCheck = doc.mcm_controls.find((c) => c.kind === "checkbox");
        return { kind: "mcm_bool", control_id: firstCheck?.id ?? "enabled", expected: true };
      }
      case "nearby_actors_gte": return { kind: "nearby_actors_gte", radius: 15, count: 1 };
      case "buff_active": return { kind: "buff_active", buff_row: 2, expected: true };
      case "quest_completed": return { kind: "quest_completed", quest_id: 1001, expected: true };
      case "sublevel_gte": return { kind: "sublevel_gte", key: 101, level: 1 };
      case "faction_agreement": return { kind: "faction_agreement", faction_a: 1, faction_b: 2, expected: 3 };
    }
  }

  function defaultAction(kind: FlowAction["kind"]): FlowAction {
    switch (kind) {
      case "set_gameplay": return { kind: "set_gameplay", key: "move_speed", value: 1.35 };
      case "revert_gameplay": return { kind: "revert_gameplay", key: "move_speed" };
      case "set_item_tweak": return { kind: "set_item_tweak", row: 1980, max_stack: 999 };
      case "set_store_tweak": return { kind: "set_store_tweak", row: 1, sell_percents: 150, buyable_stock_count: 50, is_blocked: false };
      case "set_buff_tweak": return { kind: "set_buff_tweak", row: 2, min_level: 1, max_level: 10, use_global_timer: false };
      case "set_craft_tool_tweak": return { kind: "set_craft_tool_tweak", row: 1, is_blocked: false, fail_item_row: 1980 };
      case "set_recipe_tweak": return { kind: "set_recipe_tweak", row: 1, material_count_scale: 0.5, apply_enchant_level: true };
      case "add_hook": return { kind: "add_hook", channel: "on_move_speed", mult: 1.25, add: 0, priority: 0 };
      case "give_item": return { kind: "give_item", row: 1980, count: 5 };
      case "teleport": return { kind: "teleport", x: 0, y: 50, z: 0, yaw_deg: 0, snap_ground: true };
      case "set_time": return { kind: "set_time", hour: 12, minute: 0 };
      case "set_weather": return { kind: "set_weather", rain: 0, snow: 0, cloud: 0.2, fog: 0.0, sun_brightness: 1.0, wetness: 0.0 };
      case "show_toast": return { kind: "show_toast", title: "Flow", message: "Rule activated!" };
      case "log_message": return { kind: "log_message", message: "Rule ran" };
      case "play_audio": return { kind: "play_audio", path: "chime.wav", volume: 1.0 };
      case "apply_appearance_preset": return { kind: "apply_appearance_preset", part_key: 101, mode: 0 };
      case "set_input_capture": return { kind: "set_input_capture", keyboard: false, mouse: false, camera: false };
      case "pet_summon": return { kind: "pet_summon", mercenary_no: 88001 };
      case "pet_dismiss": return { kind: "pet_dismiss", mercenary_no: 88001 };
      case "close_ui_panel": return { kind: "close_ui_panel", panel_name: "WorldMapView" };
      case "auto_pickup": return { kind: "auto_pickup" };
      case "spawn_vfx": return { kind: "spawn_vfx", path: "effect/weapon/fire_blade_aura.level.effect", tag: "fx_1", attach_player: true, socket: "Weapon_R", scale: 1.0 };
      case "vfx_playback": return { kind: "vfx_playback", tag: "fx_1", op: "set_speed", speed: 1.0, looping: true };
      case "spawn_beam_vfx": return { kind: "spawn_beam_vfx", path: "effect/magic/lightning_arc.action.effect", tag: "beam_1", source_socket: "Bip01_R_Hand", target_mode: "target_or_nearby", target_socket: "Bip01_Spine2", max_range: 25, scale: 1.0, duration: 2.0 };
      case "raycast_vfx": return { kind: "raycast_vfx", mode: "dir", origin_mode: "player_aim", max_dist: 30, travel_effect: "effect/magic/fireball_loop.level.effect", impact_effect: "effect/magic/fireball_hit.action.effect", scale: 1.0, duration: 2.0 };
      case "combat_hitstop": return { kind: "combat_hitstop", duration_ms: 80, scale: 0.08 };
      case "apply_buff": return { kind: "apply_buff", buff_row: 2, duration_ms: 5000 };
      case "remove_buff": return { kind: "remove_buff", uid: 1 };
      case "clear_buffs": return { kind: "clear_buffs" };
      case "combat_stat_bonus": return { kind: "combat_stat_bonus", stat_id: 0, delta: 100000 };
      case "add_groggy": return { kind: "add_groggy", amount: 50 };
      case "apply_impulse": return { kind: "apply_impulse", vx: 0, vy: 1, vz: 0, scalar: 3.0 };
      case "play_wwise_event": return { kind: "play_wwise_event", event_name: "Play_UI_Confirm" };
      case "set_resolution_scale": return { kind: "set_resolution_scale", scale: 1.0 };
      case "set_camera_rig": return { kind: "set_camera_rig", distance_scale: 1.25, yaw_speed: 1.15, pitch_speed: 1.15, camera_shake: true };
      case "set_gamepad_camera": return { kind: "set_gamepad_camera", sensitivity_x: 1.5, sensitivity_y: 1.5, inner_deadzone: 0.08, curve: 1.2 };
      case "set_hud_letterbox": return { kind: "set_hud_letterbox", enabled: false, scale: 1.0 };
      case "set_hud_element": return { kind: "set_hud_element", name: "MiniMapPanel", visible: false };
      case "set_blood": return { kind: "set_blood", decal_lifetime_scale: 8.0, splatter_scale: 1.5, pool_scale: 1.3, pool_lifetime_scale: 6.0, max_body_decals: 24 };
      case "set_destruction": return { kind: "set_destruction", persistent: true, lifetime_scale: 10.0, max_pieces: 250000 };
      case "set_npc_collision": return { kind: "set_npc_collision", enabled: false };
      case "set_ragdoll_tuning": return { kind: "set_ragdoll_tuning", instant_free_fall: true, motor_stiffness: 0.5, impulse_scale: 1.0, corpse_lifetime_sec: 120.0, max_dead_bodies: 80 };
      case "trigger_ragdoll": return { kind: "trigger_ragdoll", preset: "dynamic", duration_sec: 5.0 };
      case "full_heal": return { kind: "full_heal" };
      case "reset_weather": return { kind: "reset_weather" };
      case "weather_preset": return { kind: "weather_preset", preset: "storm" };
      case "toggle_godmode": return { kind: "toggle_godmode", enabled: true };
      case "auto_eat_check": return { kind: "auto_eat_check", item_row: 1980, threshold_pct: 45, cooldown_sec: 3.0 };
    }
  }

  async function handleSaveGenerate() {
    if (!onSyncGenerated || !parsed.doc || !compiled) return;
    busy = true;
    try {
      await onSyncGenerated({
        flowJson: JSON.stringify(parsed.doc, null, 2) + "\n",
        mainLua: compiled.lua,
        uses: compiled.uses,
        changes: compiled.changes,
        lua_api: compiled.lua_api,
      });
    } finally {
      busy = false;
    }
  }
</script>

<div class="fb-wrap">
  <div class="fb-bar">
    <div class="row">
      <strong>{t("Visual Flow Builder")}</strong>
      {#if compiled}
        <span class="pill plain mono">API {compiled.lua_api}</span>
        <span class="pill {compiled.changes ? 'warn' : 'ok'}">
          {compiled.changes ? t("changes: true") : t("read-only")}
        </span>
        <span class="pill plain mono">uses: {compiled.uses.join(", ") || "none"}</span>
      {/if}
    </div>
    <div class="row">
      <button class="mini-btn" onclick={() => (showPreview = !showPreview)}>
        <Icon name="code" size={12} /> {showPreview ? t("Hide Lua Preview") : t("Show Lua Preview")}
      </button>
      {#if onSyncGenerated}
        <button class="primary" disabled={busy || !parsed.doc} onclick={() => void handleSaveGenerate()}>
          <Icon name="play" size={12} /> {t("Save & Generate main.lua")}
        </button>
      {/if}
    </div>
  </div>

  {#if parsed.error || !parsed.doc}
    <div class="fb-err">
      <strong>{t("Invalid flow.json")}</strong>: {parsed.error}
      <button class="mini-btn" style="margin-left: 8px" onclick={() => onchange(JSON.stringify(defaultFlowDocument(), null, 2) + "\n")}>
        {t("Reset to starter flow")}
      </button>
    </div>
  {:else}
    {@const doc = parsed.doc}
    {#if compiled?.warnings.length}
      <div class="fb-warn">
        {#each compiled.warnings as w}<div>{w}</div>{/each}
      </div>
    {/if}

    <div class="fb-body">
      <div class="fb-editor">
        <!-- Mod metadata + MCM Controls -->
        <div class="fb-sec">
          <div class="fb-sec-head">
            <span>{t("Mod Settings Menu (MCM)")} ({doc.mcm_controls.length})</span>
            <div class="row">
              <button class="mini-btn" onclick={() => addMcmControl("checkbox")}>+ {t("Checkbox")}</button>
              <button class="mini-btn" onclick={() => addMcmControl("slider")}>+ {t("Slider")}</button>
              <button class="mini-btn" onclick={() => addMcmControl("button")}>+ {t("Button")}</button>
              <button class="mini-btn" onclick={() => addMcmControl("hotkey")}>+ {t("Hotkey")}</button>
              <button class="mini-btn" onclick={() => addMcmControl("live_readout")}>+ {t("Live Readout")}</button>
            </div>
          </div>
          <div class="row" style="margin-bottom: 8px">
            <label class="tiny muted fb-title-lbl">{t("Menu Title")}:
              <input value={doc.mcm_title ?? doc.mod_name} oninput={(e) => commit((d) => { d.mcm_title = (e.currentTarget as HTMLInputElement).value; })} />
            </label>
          </div>
          {#if !doc.mcm_controls.length}
            <p class="tiny muted">{t("No MCM controls yet. Add a Checkbox to gate rules in-game.")}</p>
          {:else}
            {#each doc.mcm_controls as ctrl, ci}
              <div class="fb-ctrl-row">
                <span class="pill plain mono tiny">{ctrl.kind}</span>
                <input
                  class="mono tiny fb-id-inp"
                  value={ctrl.id}
                  onchange={(e) => commit((d) => { d.mcm_controls[ci].id = sanitizeIdent((e.currentTarget as HTMLInputElement).value, `opt_${ci + 1}`); })}
                  title={t("Config ID")}
                />
                <input
                  class="grow"
                  value={ctrl.label}
                  oninput={(e) => commit((d) => { d.mcm_controls[ci].label = (e.currentTarget as HTMLInputElement).value; })}
                  placeholder={t("Label shown in Overlay")}
                />
                {#if ctrl.kind === "checkbox"}
                  <label class="tiny row">
                    <input type="checkbox" checked={ctrl.default_bool} onchange={(e) => commit((d) => { const c = d.mcm_controls[ci]; if (c.kind === "checkbox") c.default_bool = (e.currentTarget as HTMLInputElement).checked; })} />
                    {t("Default on")}
                  </label>
                {:else if ctrl.kind === "slider"}
                  <label class="tiny row">{t("Def")}:
                    <input type="number" step="0.1" class="mono fb-num" value={ctrl.default_num} oninput={(e) => commit((d) => { const c = d.mcm_controls[ci]; if (c.kind === "slider") c.default_num = numOr((e.currentTarget as HTMLInputElement).value, 0); })} />
                  </label>
                  <label class="tiny row">{t("Range")}:
                    <input type="number" step="0.1" class="mono fb-num" value={ctrl.min} oninput={(e) => commit((d) => { const c = d.mcm_controls[ci]; if (c.kind === "slider") c.min = numOr((e.currentTarget as HTMLInputElement).value, 0); })} />
                    <span>..</span>
                    <input type="number" step="0.1" class="mono fb-num" value={ctrl.max} oninput={(e) => commit((d) => { const c = d.mcm_controls[ci]; if (c.kind === "slider") c.max = numOr((e.currentTarget as HTMLInputElement).value, 1); })} />
                  </label>
                {:else if ctrl.kind === "hotkey"}
                  <label class="tiny row">{t("Default key")}:
                    <input class="mono fb-id-inp" value={ctrl.default_hotkey} placeholder="f8" oninput={(e) => commit((d) => { const c = d.mcm_controls[ci]; if (c.kind === "hotkey") c.default_hotkey = (e.currentTarget as HTMLInputElement).value; })} />
                  </label>
                {:else if ctrl.kind === "live_readout"}
                  <select value={ctrl.metric} onchange={(e) => commit((d) => { const c = d.mcm_controls[ci]; if (c.kind === "live_readout") c.metric = (e.currentTarget as HTMLSelectElement).value as HudMetric; })}>
                    {#each HUD_METRIC_OPTIONS as mo}<option value={mo.value}>{mo.label}</option>{/each}
                  </select>
                {/if}
                <button class="icon-btn" onclick={() => removeMcmControl(ci)} title={t("Remove")}><Icon name="trash" size={13} /></button>
              </div>
            {/each}
          {/if}
        </div>

        <!-- 2D HUD Overlay Designer -->
        <div class="fb-sec">
          <div class="fb-sec-head">
            <span>{t("2D HUD Overlay Designer")} ({(doc.hud_elements ?? []).length})</span>
            <div class="row">
              <label class="tiny row" style="font-weight: 400">
                <input
                  type="checkbox"
                  style="width: auto"
                  checked={doc.hud_suppress_menus !== false}
                  onchange={(e) => commit((d) => { d.hud_suppress_menus = (e.currentTarget as HTMLInputElement).checked; })}
                />
                {t("Hide on Map & Menus")}
              </label>
              <button class="mini-btn" onclick={addHudElement}>+ {t("Add HUD Box")}</button>
            </div>
          </div>
          {#if !(doc.hud_elements ?? []).length}
            <p class="tiny muted">{t("No HUD boxes yet. Drag boxes on a 16:9 canvas to draw live HP, Stamina, FPS, or Target info via bsx.draw.")}</p>
          {:else}
            <div
              class="hud-canvas"
              role="application"
              aria-label={t("2D HUD Overlay Designer")}
              bind:this={hudCanvasEl}
              onpointermove={moveHudDrag}
              onpointerup={endHudDrag}
              onpointercancel={endHudDrag}
            >
              <span class="hud-canvas-tag mono">16:9</span>
              {#each doc.hud_elements ?? [] as el, hi (el.id)}
                <div
                  class="hud-box"
                  class:dragging={dragHudIdx === hi}
                  style={`left:${el.x_pct}%;top:${el.y_pct}%;color:${el.color || "#F8FAFC"};background:${el.bg === false ? "transparent" : "rgba(11,14,22,0.82)"}`}
                  role="button"
                  tabindex="0"
                  onpointerdown={(e) => startHudDrag(hi, e)}
                >
                  <span class="mono">{el.label ? `${el.label}: ` : ""}[{el.metric}]</span>
                </div>
              {/each}
            </div>
            {#each doc.hud_elements ?? [] as el, hi (el.id)}
              <div class="fb-ctrl-row">
                <span class="pill plain mono tiny">{hi + 1}</span>
                <input
                  class="grow"
                  value={el.label}
                  placeholder={t("Prefix label")}
                  oninput={(e) => commit((d) => { if (d.hud_elements?.[hi]) d.hud_elements[hi].label = (e.currentTarget as HTMLInputElement).value; })}
                />
                <select value={el.metric} onchange={(e) => commit((d) => { if (d.hud_elements?.[hi]) d.hud_elements[hi].metric = (e.currentTarget as HTMLSelectElement).value as HudMetric; })}>
                  {#each HUD_METRIC_OPTIONS as mo}<option value={mo.value}>{mo.label}</option>{/each}
                </select>
                <label class="tiny row">X% <input type="number" min="0" max="96" step="1" class="mono fb-num-sm" value={el.x_pct} oninput={(e) => commit((d) => { if (d.hud_elements?.[hi]) d.hud_elements[hi].x_pct = numOr((e.currentTarget as HTMLInputElement).value, 3); })} /></label>
                <label class="tiny row">Y% <input type="number" min="0" max="96" step="1" class="mono fb-num-sm" value={el.y_pct} oninput={(e) => commit((d) => { if (d.hud_elements?.[hi]) d.hud_elements[hi].y_pct = numOr((e.currentTarget as HTMLInputElement).value, 6); })} /></label>
                <label class="tiny row">{t("Scale")} <input type="number" min="0.6" max="2.5" step="0.1" class="mono fb-num-sm" value={el.scale ?? 1.0} oninput={(e) => commit((d) => { if (d.hud_elements?.[hi]) d.hud_elements[hi].scale = numOr((e.currentTarget as HTMLInputElement).value, 1.0); })} /></label>
                <input type="color" class="hud-col-inp" value={(el.color || "#F8FAFC").slice(0, 7)} oninput={(e) => commit((d) => { if (d.hud_elements?.[hi]) d.hud_elements[hi].color = (e.currentTarget as HTMLInputElement).value; })} />
                <label class="tiny row"><input type="checkbox" style="width: auto" checked={el.bg !== false} onchange={(e) => commit((d) => { if (d.hud_elements?.[hi]) d.hud_elements[hi].bg = (e.currentTarget as HTMLInputElement).checked; })} /> {t("Bg")}</label>
                <button class="icon-btn" onclick={() => removeHudElement(hi)} title={t("Remove")}><Icon name="trash" size={13} /></button>
              </div>
            {/each}
          {/if}
        </div>

        <!-- Rules List -->
        <div class="fb-sec">
          <div class="fb-sec-head">
            <span>{t("Trigger -> Condition -> Action Rules")} ({doc.rules.length})</span>
            <button class="mini-btn" onclick={addRule}>+ {t("Add Rule")}</button>
          </div>
          {#each doc.rules as rule, ri (rule.id)}
            <div class="fb-rule" class:disabled={!rule.enabled}>
              <div class="fb-rule-head">
                <input
                  type="checkbox"
                  style="width: auto; margin: 0"
                  checked={rule.enabled}
                  onchange={(e) => commit((d) => { d.rules[ri].enabled = (e.currentTarget as HTMLInputElement).checked; })}
                />
                <input
                  class="grow fb-rule-name"
                  value={rule.name}
                  oninput={(e) => commit((d) => { d.rules[ri].name = (e.currentTarget as HTMLInputElement).value; })}
                />
                <button class="icon-btn" onclick={() => removeRule(ri)} title={t("Delete rule")}><Icon name="trash" size={13} /></button>
              </div>

              <!-- WHEN -->
              <div class="fb-stage">
                <span class="stage-tag when">WHEN</span>
                <div class="row grow">
                  <select
                    value={rule.trigger.kind}
                    onchange={(e) => commit((d) => { d.rules[ri].trigger = defaultTrigger((e.currentTarget as HTMLSelectElement).value as FlowTrigger["kind"], d); })}
                  >
                    <option value="on_world_ready">{t("World Loaded")}</option>
                    <option value="on_hook">{t("Managed Gameplay Hook (auto on/off)")}</option>
                    <option value="on_button">{t("MCM Button Clicked")}</option>
                    <option value="on_mcm_hotkey">{t("MCM Hotkey Pressed")}</option>
                    <option value="on_hotkey">{t("Hotkey Pressed")}</option>
                    <option value="on_frame_interval">{t("Repeating Timer")}</option>
                    <option value="on_battle_start">{t("Combat Started")}</option>
                    <option value="on_battle_end">{t("Combat Ended")}</option>
                    <option value="on_equip_change">{t("Equipment Changed")}</option>
                    <option value="on_save_load">{t("Save Loaded")}</option>
                    <option value="on_fishing_result">{t("Fishing Result")}</option>
                    <option value="on_loot_pickup">{t("Loot Picked Up")}</option>
                    <option value="on_skill_learned">{t("Skill Learned")}</option>
                    <option value="on_pet_summoned">{t("Pet Summoned / Dismissed")}</option>
                    <option value="on_quest_dialogue">{t("Quest Dialogue")}</option>
                    <option value="on_journal_unlocked">{t("Journal Unlocked")}</option>
                    <option value="on_minigame_record">{t("Minigame Record")}</option>
                    <option value="on_boss_rush_event">{t("Boss Rush Phase")}</option>
                    <option value="weapon_draw">{t("Weapon Draw / Sheathe")}</option>
                    <option value="on_mount_changed">{t("Mount Changed")}</option>
                    <option value="on_grab_changed">{t("Held Target Changed")}</option>
                    <option value="on_attack_hit">{t("Attack Hit")}</option>
                    <option value="on_kill">{t("Enemy Killed")}</option>
                    <option value="on_just_action">{t("Just Guard / Dodge")}</option>
                    <option value="on_groggy_changed">{t("Groggy State Changed")}</option>
                    <option value="on_buff_applied">{t("Buff Applied")}</option>
                    <option value="on_buff_removed">{t("Buff Removed")}</option>
                    {#each ["interaction_request", "interaction_received", "interaction_result"] as event}
                      <option value={"on_" + event}>{event}</option>
                    {/each}
                  </select>
                  {#if rule.trigger.kind === "weapon_draw"}
                    <select value={rule.trigger.state ?? "any"} onchange={(e) => commit((d) => { const tr = d.rules[ri].trigger; if (tr.kind === "weapon_draw") tr.state = (e.currentTarget as HTMLSelectElement).value as "any" | "drawn" | "sheathed"; })}>
                      <option value="any">{t("Any transition")}</option>
                      <option value="drawn">{t("Drawn")}</option>
                      <option value="sheathed">{t("Sheathed")}</option>
                    </select>
                  {:else if rule.trigger.kind === "on_interaction_request" || rule.trigger.kind === "on_interaction_received" || rule.trigger.kind === "on_interaction_result"}
                    <input class="mono fb-id-inp" value={rule.trigger.interaction_name ?? ""}
                      aria-label="interaction_name" placeholder={"interaction_name (" + t("Optional") + ")"}
                      oninput={(e) => commit((d) => {
                        const tr = d.rules[ri].trigger;
                        if (tr.kind === "on_interaction_request" || tr.kind === "on_interaction_received" || tr.kind === "on_interaction_result")
                          tr.interaction_name = (e.currentTarget as HTMLInputElement).value;
                      })} />
                  {:else if rule.trigger.kind === "on_hotkey"}
                    <input class="mono fb-id-inp" value={rule.trigger.hotkey} placeholder="ctrl+f7" oninput={(e) => commit((d) => { const tr = d.rules[ri].trigger; if (tr.kind === "on_hotkey") tr.hotkey = (e.currentTarget as HTMLInputElement).value; })} />
                  {:else if rule.trigger.kind === "on_button"}
                    {@const mcmButtons = doc.mcm_controls.filter((c) => c.kind === "button")}
                    {#if mcmButtons.length}
                      <select value={rule.trigger.control_id} onchange={(e) => commit((d) => { const tr = d.rules[ri].trigger; if (tr.kind === "on_button") tr.control_id = (e.currentTarget as HTMLSelectElement).value; })}>
                        {#each mcmButtons as b}<option value={b.id}>{b.label || b.id}</option>{/each}
                      </select>
                    {:else}
                      <input class="mono fb-id-inp" value={rule.trigger.control_id} placeholder="btn_1" oninput={(e) => commit((d) => { const tr = d.rules[ri].trigger; if (tr.kind === "on_button") tr.control_id = (e.currentTarget as HTMLInputElement).value; })} />
                    {/if}
                  {:else if rule.trigger.kind === "on_mcm_hotkey"}
                    {@const mcmHotkeys = doc.mcm_controls.filter((c) => c.kind === "hotkey")}
                    {#if mcmHotkeys.length}
                      <select value={rule.trigger.control_id} onchange={(e) => commit((d) => { const tr = d.rules[ri].trigger; if (tr.kind === "on_mcm_hotkey") tr.control_id = (e.currentTarget as HTMLSelectElement).value; })}>
                        {#each mcmHotkeys as hk}<option value={hk.id}>{hk.label || hk.id} ({hk.kind === "hotkey" ? hk.default_hotkey : ""})</option>{/each}
                      </select>
                    {:else}
                      <input class="mono fb-id-inp" value={rule.trigger.control_id} placeholder="hk_1" oninput={(e) => commit((d) => { const tr = d.rules[ri].trigger; if (tr.kind === "on_mcm_hotkey") tr.control_id = (e.currentTarget as HTMLInputElement).value; })} />
                    {/if}
                  {:else if rule.trigger.kind === "on_frame_interval"}
                    <label class="tiny row">{t("Every")}
                      <input type="number" min="50" step="50" class="mono fb-num-md" value={rule.trigger.interval_ms} oninput={(e) => commit((d) => { const tr = d.rules[ri].trigger; if (tr.kind === "on_frame_interval") tr.interval_ms = Number((e.currentTarget as HTMLInputElement).value) || 500; })} /> ms
                    </label>
                  {:else if rule.trigger.kind === "on_hook"}
                    <select value={rule.trigger.channel} onchange={(e) => commit((d) => { const tr = d.rules[ri].trigger; if (tr.kind === "on_hook") tr.channel = (e.currentTarget as HTMLSelectElement).value; })}>
                      {#each HOOK_CHANNEL_LIST as ch}<option value={ch}>{ch}</option>{/each}
                    </select>
                    {#if rule.trigger.channel === "on_damage"}
                      <select value={rule.trigger.target ?? "dealt"} onchange={(e) => commit((d) => { const tr = d.rules[ri].trigger; if (tr.kind === "on_hook") tr.target = (e.currentTarget as HTMLSelectElement).value as "dealt" | "taken"; })}>
                        <option value="dealt">dealt</option>
                        <option value="taken">taken</option>
                      </select>
                    {/if}
                    {@const hookSliders = doc.mcm_controls.filter((c) => c.kind === "slider")}
                    {#if hookSliders.length}
                      <select
                        title={t("Optional: bind hook multiplier to an MCM slider")}
                        value={rule.trigger.mult_mcm_id ?? ""}
                        onchange={(e) => commit((d) => { const tr = d.rules[ri].trigger; if (tr.kind === "on_hook") tr.mult_mcm_id = (e.currentTarget as HTMLSelectElement).value || undefined; })}
                      >
                        <option value="">{t("Fixed x")}</option>
                        {#each hookSliders as s}<option value={s.id}>MCM: {s.label || s.id}</option>{/each}
                      </select>
                    {/if}
                    {#if !rule.trigger.mult_mcm_id}
                      <label class="tiny row" title={t("Multiplier applied to this hook channel")}>x
                        <input type="number" step="0.05" class="mono fb-num" value={rule.trigger.mult} oninput={(e) => commit((d) => { const tr = d.rules[ri].trigger; if (tr.kind === "on_hook") tr.mult = numOr((e.currentTarget as HTMLInputElement).value, 1); })} />
                      </label>
                    {/if}
                    <label class="tiny row" title={t("Flat additive offset")}>+
                      <input type="number" step="0.05" class="mono fb-num" value={rule.trigger.add} oninput={(e) => commit((d) => { const tr = d.rules[ri].trigger; if (tr.kind === "on_hook") tr.add = numOr((e.currentTarget as HTMLInputElement).value, 0); })} />
                    </label>
                    <label class="tiny row" title={t("Hook chain priority (-1000..1000)")}>P
                      <input type="number" min="-1000" max="1000" step="1" class="mono fb-num-sm" value={rule.trigger.priority} oninput={(e) => commit((d) => { const tr = d.rules[ri].trigger; if (tr.kind === "on_hook") tr.priority = numOr((e.currentTarget as HTMLInputElement).value, 0); })} />
                    </label>
                  {/if}
                </div>
              </div>

              <!-- IF -->
              <div class="fb-stage">
                <span class="stage-tag iftag">IF</span>
                <div class="fb-list grow">
                  {#each rule.conditions as cond, ci}
                    <div class="row fb-chip">
                      <select
                        value={cond.kind}
                        onchange={(e) => commit((d) => { d.rules[ri].conditions[ci] = defaultCondition((e.currentTarget as HTMLSelectElement).value as FlowCondition["kind"], d); })}
                      >
                        <option value="mcm_bool">{t("MCM Checkbox")}</option>
                        <option value="in_town">{t("In Town")}</option>
                        <option value="in_safe_zone">{t("In Safe Zone")}</option>
                        <option value="in_battle">{t("In Combat")}</option>
                        <option value="weapon_out">{t("Weapon Drawn")}</option>
                        <option value="in_cc_state">{t("Crowd Controlled")}</option>
                        <option value="world_map_open">{t("World Map Open")}</option>
                        <option value="main_menu_open">{t("Main Menu Open")}</option>
                        <option value="menu_open">{t("Any UI Menu Open")}</option>
                        <option value="weight_level_gte">{t("Weight Level >=")}</option>
                        <option value="time_between">{t("Time Between Hours")}</option>
                        <option value="nearby_actors_gte">{t("Nearby Actors >=")}</option>
                        <option value="buff_active">{t("Buff Active")}</option>
                        <option value="quest_completed">{t("Quest Completed")}</option>
                        <option value="sublevel_gte">{t("Skill Sublevel >=")}</option>
                        <option value="faction_agreement">{t("Faction Agreement")}</option>
                      </select>
                      {#if cond.kind === "in_battle" || cond.kind === "weapon_out" || cond.kind === "in_cc_state" || cond.kind === "in_town" || cond.kind === "in_safe_zone" || cond.kind === "world_map_open" || cond.kind === "main_menu_open" || cond.kind === "menu_open"}
                        <select value={cond.expected ? "yes" : "no"} onchange={(e) => commit((d) => { const c = d.rules[ri].conditions[ci] as { expected: boolean }; c.expected = (e.currentTarget as HTMLSelectElement).value === "yes"; })}>
                          <option value="yes">{t("is true")}</option>
                          <option value="no">{t("is false")}</option>
                        </select>
                      {:else if cond.kind === "mcm_bool"}
                        <input class="mono tiny fb-id-inp" value={cond.control_id} oninput={(e) => commit((d) => { const c = d.rules[ri].conditions[ci]; if (c.kind === "mcm_bool") c.control_id = (e.currentTarget as HTMLInputElement).value; })} />
                        <select value={cond.expected ? "yes" : "no"} onchange={(e) => commit((d) => { const c = d.rules[ri].conditions[ci]; if (c.kind === "mcm_bool") c.expected = (e.currentTarget as HTMLSelectElement).value === "yes"; })}>
                          <option value="yes">{t("is ON")}</option>
                          <option value="no">{t("is OFF")}</option>
                        </select>
                      {:else if cond.kind === "weight_level_gte"}
                        <input type="number" min="0" max="5" class="mono fb-num-sm" value={cond.level} oninput={(e) => commit((d) => { const c = d.rules[ri].conditions[ci]; if (c.kind === "weight_level_gte") c.level = Number((e.currentTarget as HTMLInputElement).value) || 0; })} />
                      {:else if cond.kind === "time_between"}
                        <input type="number" min="0" max="23" class="mono fb-num-sm" value={cond.start_hour} oninput={(e) => commit((d) => { const c = d.rules[ri].conditions[ci]; if (c.kind === "time_between") c.start_hour = Number((e.currentTarget as HTMLInputElement).value) || 0; })} />
                        <span class="tiny">h ..</span>
                        <input type="number" min="0" max="23" class="mono fb-num-sm" value={cond.end_hour} oninput={(e) => commit((d) => { const c = d.rules[ri].conditions[ci]; if (c.kind === "time_between") c.end_hour = Number((e.currentTarget as HTMLInputElement).value) || 0; })} />
                        <span class="tiny">h</span>
                      {:else if cond.kind === "nearby_actors_gte"}
                        <input type="number" min="1" max="100" class="mono fb-num" value={cond.count} oninput={(e) => commit((d) => { const c = d.rules[ri].conditions[ci]; if (c.kind === "nearby_actors_gte") c.count = Number((e.currentTarget as HTMLInputElement).value) || 1; })} />
                        <span class="tiny">{t("within")}</span>
                        <input type="number" min="1" max="200" class="mono fb-num" value={cond.radius} oninput={(e) => commit((d) => { const c = d.rules[ri].conditions[ci]; if (c.kind === "nearby_actors_gte") c.radius = Number((e.currentTarget as HTMLInputElement).value) || 10; })} />
                        <span class="tiny">m</span>
                      {:else if cond.kind === "buff_active"}
                        <label class="tiny row">Row <input type="number" min="0" class="mono fb-num" value={cond.buff_row} oninput={(e) => commit((d) => { const c = d.rules[ri].conditions[ci]; if (c.kind === "buff_active") c.buff_row = Number((e.currentTarget as HTMLInputElement).value) || 0; })} /></label>
                        <button type="button" class="mini-btn" disabled={!liveConnected} title={liveConnected ? t("Pick from Running Game") : t("Connect Live Game Inspector ([Lua] DevMode=1) to pick rows")} onclick={() => openPicker("buffs", t("Buffs"), (h) => commit((d) => { const c = d.rules[ri].conditions[ci]; if (c.kind === "buff_active") c.buff_row = h.row; }))}>{t("Pick")}</button>
                        <select value={cond.expected ? "yes" : "no"} onchange={(e) => commit((d) => { const c = d.rules[ri].conditions[ci]; if (c.kind === "buff_active") c.expected = (e.currentTarget as HTMLSelectElement).value === "yes"; })}>
                          <option value="yes">{t("is active")}</option>
                          <option value="no">{t("is inactive")}</option>
                        </select>
                      {:else if cond.kind === "quest_completed"}
                        <label class="tiny row">Quest <input type="number" min="0" class="mono fb-num-md" value={cond.quest_id} oninput={(e) => commit((d) => { const c = d.rules[ri].conditions[ci]; if (c.kind === "quest_completed") c.quest_id = Number((e.currentTarget as HTMLInputElement).value) || 0; })} /></label>
                        <button type="button" class="mini-btn" disabled={!liveConnected} title={liveConnected ? t("Pick from Running Game") : t("Connect Live Game Inspector ([Lua] DevMode=1) to pick rows")} onclick={() => openPicker("quests", t("Quests"), (h) => commit((d) => { const c = d.rules[ri].conditions[ci]; if (c.kind === "quest_completed") c.quest_id = h.key || h.row; }))}>{t("Pick")}</button>
                        <select value={cond.expected ? "yes" : "no"} onchange={(e) => commit((d) => { const c = d.rules[ri].conditions[ci]; if (c.kind === "quest_completed") c.expected = (e.currentTarget as HTMLSelectElement).value === "yes"; })}>
                          <option value="yes">{t("completed")}</option>
                          <option value="no">{t("not completed")}</option>
                        </select>
                      {:else if cond.kind === "sublevel_gte"}
                        <label class="tiny row">Key <input type="number" min="0" class="mono fb-num" value={cond.key} oninput={(e) => commit((d) => { const c = d.rules[ri].conditions[ci]; if (c.kind === "sublevel_gte") c.key = Number((e.currentTarget as HTMLInputElement).value) || 0; })} /></label>
                        <button type="button" class="mini-btn" disabled={!liveConnected} title={liveConnected ? t("Pick from Running Game") : t("Connect Live Game Inspector ([Lua] DevMode=1) to pick rows")} onclick={() => openPicker("skills", t("Skills"), (h) => commit((d) => { const c = d.rules[ri].conditions[ci]; if (c.kind === "sublevel_gte") c.key = h.key || h.row; }))}>{t("Pick")}</button>
                        <label class="tiny row">&gt;= <input type="number" min="0" class="mono fb-num" value={cond.level} oninput={(e) => commit((d) => { const c = d.rules[ri].conditions[ci]; if (c.kind === "sublevel_gte") c.level = Number((e.currentTarget as HTMLInputElement).value) || 0; })} /></label>
                      {:else if cond.kind === "faction_agreement"}
                        <label class="tiny row">A <input type="number" min="0" max="65535" class="mono fb-num" value={cond.faction_a} oninput={(e) => commit((d) => { const c = d.rules[ri].conditions[ci]; if (c.kind === "faction_agreement") c.faction_a = Number((e.currentTarget as HTMLInputElement).value) || 0; })} /></label>
                        <label class="tiny row">B <input type="number" min="0" max="65535" class="mono fb-num" value={cond.faction_b} oninput={(e) => commit((d) => { const c = d.rules[ri].conditions[ci]; if (c.kind === "faction_agreement") c.faction_b = Number((e.currentTarget as HTMLInputElement).value) || 0; })} /></label>
                        <label class="tiny row">== <input type="number" min="0" max="5" class="mono fb-num-sm" value={cond.expected} oninput={(e) => commit((d) => { const c = d.rules[ri].conditions[ci]; if (c.kind === "faction_agreement") c.expected = Number((e.currentTarget as HTMLInputElement).value) || 0; })} /></label>
                      {/if}
                      <button class="icon-btn" onclick={() => commit((d) => { d.rules[ri].conditions.splice(ci, 1); })}><Icon name="x" size={12} /></button>
                    </div>
                  {/each}
                  <button class="mini-btn self-start" onclick={() => commit((d) => { d.rules[ri].conditions.push(defaultCondition("in_town", d)); })}>+ {t("Condition")}</button>
                </div>
              </div>

              <!-- THEN -->
              {#if rule.trigger.kind !== "on_hook"}
                <div class="fb-stage">
                  <span class="stage-tag then">THEN</span>
                  <div class="fb-list grow">
                    {#each rule.actions as act, ai}
                      <div class="row fb-chip">
                        <select
                          value={act.kind}
                          onchange={(e) => commit((d) => { d.rules[ri].actions[ai] = defaultAction((e.currentTarget as HTMLSelectElement).value as FlowAction["kind"]); })}
                        >
                          <option value="set_gameplay">{t("Set Gameplay Value")}</option>
                          <option value="revert_gameplay">{t("Revert Gameplay Value")}</option>
                          <option value="set_item_tweak">{t("Tweak Item Stack/Durability/Cooldown")}</option>
                          <option value="set_store_tweak">{t("Tweak Store")}</option>
                          <option value="set_buff_tweak">{t("Tweak Buff")}</option>
                          <option value="set_craft_tool_tweak">{t("Tweak Craft Tool")}</option>
                          <option value="set_recipe_tweak">{t("Tweak Recipe")}</option>
                          <option value="add_hook">{t("Register Shared Hook")}</option>
                          <option value="give_item">{t("Give Item")}</option>
                          <option value="teleport">{t("Teleport Player")}</option>
                          <option value="set_time">{t("Set Time of Day")}</option>
                          <option value="set_weather">{t("Set Weather")}</option>
                          <option value="show_toast">{t("Show Toast")}</option>
                          <option value="log_message">{t("Log Message")}</option>
                          <option value="play_audio">{t("Play Audio (WAV)")}</option>
                          <option value="apply_appearance_preset">{t("Set Wardrobe Part")}</option>
                          <option value="set_input_capture">{t("Set Input Capture")}</option>
                          <option value="pet_summon">{t("Summon Pet")}</option>
                          <option value="pet_dismiss">{t("Dismiss Pet")}</option>
                          <option value="close_ui_panel">{t("Close UI Panel")}</option>
                          <option value="auto_pickup">{t("Auto Pickup Nearby")}</option>
                          <option value="spawn_vfx">{t("Spawn Native VFX (.effect)")}</option>
                          <option value="vfx_playback">{t("Control VFX Playback")}</option>
                          <option value="spawn_beam_vfx">{t("Spawn Beam / Tether VFX")}</option>
                          <option value="raycast_vfx">{t("3D Raycast Projectile")}</option>
                          <option value="combat_hitstop">{t("Trigger Hitstop")}</option>
                          <option value="apply_buff">{t("Apply Buff")}</option>
                          <option value="remove_buff">{t("Remove Buff")}</option>
                          <option value="clear_buffs">{t("Clear Buffs")}</option>
                          <option value="combat_stat_bonus">{t("Set Combat Stat Bonus")}</option>
                          <option value="add_groggy">{t("Add Actor Groggy")}</option>
                          <option value="apply_impulse">{t("Apply Actor Impulse")}</option>
                          <option value="play_wwise_event">{t("Post Wwise Audio Event")}</option>
                          <option value="set_resolution_scale">{t("Set Resolution Scale")}</option>
                          <option value="set_camera_rig">{t("Set Camera Rig")}</option>
                          <option value="set_gamepad_camera">{t("Set Gamepad Camera")}</option>
                          <option value="set_hud_letterbox">{t("Set HUD Letterbox")}</option>
                          <option value="set_hud_element">{t("Show/Hide Native HUD Element")}</option>
                          <option value="set_blood">{t("Set Blood & Decals")}</option>
                          <option value="set_destruction">{t("Set Physics Destruction")}</option>
                          <option value="set_npc_collision">{t("Set NPC Collision")}</option>
                          <option value="set_ragdoll_tuning">{t("Set Ragdoll Tuning")}</option>
                          <option value="trigger_ragdoll">{t("Trigger Ragdoll Preset")}</option>
                          <option value="full_heal">{t("Full Heal Player")}</option>
                          <option value="weather_preset">{t("Apply Weather Preset")}</option>
                          <option value="reset_weather">{t("Reset Weather to Native")}</option>
                          <option value="toggle_godmode">{t("Set God Mode (No Dmg + Fall)")}</option>
                          <option value="auto_eat_check">{t("Auto-Eat Food Check")}</option>
                        </select>
                        {#if act.kind === "set_gameplay"}
                          {@const gpSliders = doc.mcm_controls.filter((c) => c.kind === "slider")}
                          <select value={act.key} onchange={(e) => {
                            const key = (e.currentTarget as HTMLSelectElement).value;
                            const meta = GAMEPLAY_KEYS_META.find((g) => g.key === key);
                            commit((d) => {
                              const a = d.rules[ri].actions[ai];
                              if (a.kind === "set_gameplay") { a.key = key; if (meta) a.value = meta.def; if (typeof a.value === "boolean") a.mcm_slider_id = undefined; }
                            });
                          }}>
                            {#each GAMEPLAY_KEYS_META as gm}<option value={gm.key}>{gm.label}</option>{/each}
                          </select>
                          {#if typeof act.value === "boolean"}
                            <input type="checkbox" style="width: auto" checked={act.value} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_gameplay") a.value = (e.currentTarget as HTMLInputElement).checked; })} />
                          {:else}
                            {#if gpSliders.length}
                              <select
                                title={t("Optional: bind value to an MCM slider")}
                                value={act.mcm_slider_id ?? ""}
                                onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_gameplay") a.mcm_slider_id = (e.currentTarget as HTMLSelectElement).value || undefined; })}
                              >
                                <option value="">{t("Fixed")}</option>
                                {#each gpSliders as s}<option value={s.id}>MCM: {s.label || s.id}</option>{/each}
                              </select>
                            {/if}
                            {#if !act.mcm_slider_id}
                              <input type="number" step="0.05" class="mono fb-num" value={act.value} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_gameplay") a.value = numOr((e.currentTarget as HTMLInputElement).value, 0); })} />
                            {/if}
                          {/if}
                        {:else if act.kind === "revert_gameplay"}
                          <select value={act.key} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "revert_gameplay") a.key = (e.currentTarget as HTMLSelectElement).value; })}>
                            {#each GAMEPLAY_KEYS_META as gm}<option value={gm.key}>{gm.label}</option>{/each}
                          </select>
                        {:else if act.kind === "give_item"}
                          <label class="tiny row">Row <input type="number" min="0" class="mono fb-num" value={act.row} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "give_item") a.row = numOr((e.currentTarget as HTMLInputElement).value, 0); })} /></label>
                          <button type="button" class="mini-btn" disabled={!liveConnected} title={liveConnected ? t("Pick from Running Game") : t("Connect Live Game Inspector ([Lua] DevMode=1) to pick rows")} onclick={() => openPicker("items", t("Items"), (h) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "give_item") a.row = h.row; }))}>{t("Pick")}</button>
                          <label class="tiny row">x <input type="number" min="1" class="mono fb-num" value={act.count} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "give_item") a.count = Math.max(1, numOr((e.currentTarget as HTMLInputElement).value, 1)); })} /></label>
                        {:else if act.kind === "teleport"}
                          <input type="number" step="1" class="mono fb-num-md" title="X" value={act.x} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "teleport") a.x = numOr((e.currentTarget as HTMLInputElement).value, 0); })} />
                          <input type="number" step="1" class="mono fb-num-md" title="Y" value={act.y} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "teleport") a.y = numOr((e.currentTarget as HTMLInputElement).value, 0); })} />
                          <input type="number" step="1" class="mono fb-num-md" title="Z" value={act.z} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "teleport") a.z = numOr((e.currentTarget as HTMLInputElement).value, 0); })} />
                          <label class="tiny row" title={t("Facing yaw in degrees (leave blank to keep)")}>Yaw <input type="number" step="5" class="mono fb-num-sm" value={act.yaw_deg ?? ""} placeholder="-" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "teleport") { const raw = (e.currentTarget as HTMLInputElement).value.trim(); a.yaw_deg = raw === "" ? undefined : numOr(raw, 0); } })} /></label>
                          <label class="tiny row"><input type="checkbox" style="width: auto" checked={act.snap_ground !== false} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "teleport") a.snap_ground = (e.currentTarget as HTMLInputElement).checked; })} /> {t("Snap")}</label>
                          <button type="button" class="mini-btn" disabled={!liveConnected || tpBusy} title={liveConnected ? t("Fill XYZ from running player position") : t("Connect Live Game Inspector ([Lua] DevMode=1) to capture coordinates")} onclick={() => void fillCurrentCoords(ri, ai)}>{tpBusy ? "..." : t("Here")}</button>
                        {:else if act.kind === "show_toast"}
                          <input class="fb-id-inp" value={act.title} placeholder="Title" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "show_toast") a.title = (e.currentTarget as HTMLInputElement).value; })} />
                          <input class="grow" value={act.message} placeholder="Message" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "show_toast") a.message = (e.currentTarget as HTMLInputElement).value; })} />
                        {:else if act.kind === "log_message"}
                          <input class="grow" value={act.message} placeholder="Log line" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "log_message") a.message = (e.currentTarget as HTMLInputElement).value; })} />
                        {:else if act.kind === "set_time"}
                          <label class="tiny row">H <input type="number" min="0" max="23" class="mono fb-num-sm" value={act.hour} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_time") a.hour = numOr((e.currentTarget as HTMLInputElement).value, 0); })} /></label>
                          <label class="tiny row">M <input type="number" min="0" max="59" class="mono fb-num-sm" value={act.minute} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_time") a.minute = numOr((e.currentTarget as HTMLInputElement).value, 0); })} /></label>
                        {:else if act.kind === "set_item_tweak"}
                          <label class="tiny row">Row <input type="number" min="0" class="mono fb-num-md" value={act.row} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_item_tweak") a.row = numOr((e.currentTarget as HTMLInputElement).value, 0); })} /></label>
                          <button type="button" class="mini-btn" disabled={!liveConnected} title={liveConnected ? t("Pick from Running Game") : t("Connect Live Game Inspector ([Lua] DevMode=1) to pick rows")} onclick={() => openPicker("items", t("Items"), (h) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_item_tweak") a.row = h.row; }))}>{t("Pick")}</button>
                          <label class="tiny row">Stack <input type="number" min="1" class="mono fb-num-md" value={act.max_stack ?? ""} placeholder="-" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_item_tweak") { const raw = (e.currentTarget as HTMLInputElement).value.trim(); a.max_stack = raw === "" ? undefined : Math.max(1, numOr(raw, 1)); } })} /></label>
                          <label class="tiny row">Dur <input type="number" min="0" max="65535" class="mono fb-num-md" value={act.max_durability ?? ""} placeholder="-" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_item_tweak") { const raw = (e.currentTarget as HTMLInputElement).value.trim(); a.max_durability = raw === "" ? undefined : Math.max(0, numOr(raw, 0)); } })} /></label>
                          <label class="tiny row">Cooldown ms <input type="number" min="0" max="3600000" class="mono fb-num-lg" value={act.cooldown_ms ?? ""} placeholder="-" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_item_tweak") { const raw = (e.currentTarget as HTMLInputElement).value.trim(); a.cooldown_ms = raw === "" ? undefined : Math.max(0, numOr(raw, 0)); } })} /></label>
                        {:else if act.kind === "set_store_tweak"}
                          <label class="tiny row">Row <input type="number" min="0" class="mono fb-num" value={act.row} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_store_tweak") a.row = numOr((e.currentTarget as HTMLInputElement).value, 0); })} /></label>
                          <button type="button" class="mini-btn" disabled={!liveConnected} title={liveConnected ? t("Pick from Running Game") : t("Connect Live Game Inspector ([Lua] DevMode=1) to pick rows")} onclick={() => openPicker("stores", t("Stores"), (h) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_store_tweak") a.row = h.row; }))}>{t("Pick")}</button>
                          <label class="tiny row">Sell% <input type="number" min="0" max="10000" class="mono fb-num" value={act.sell_percents ?? ""} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_store_tweak") { const raw = (e.currentTarget as HTMLInputElement).value.trim(); a.sell_percents = raw === "" ? undefined : numOr(raw, 0); } })} /></label>
                          <label class="tiny row">Stock <input type="number" min="-1" max="1000000" class="mono fb-num" value={act.buyable_stock_count ?? ""} placeholder="-" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_store_tweak") { const raw = (e.currentTarget as HTMLInputElement).value.trim(); a.buyable_stock_count = raw === "" ? undefined : numOr(raw, 0); } })} /></label>
                          <label class="tiny row"><input type="checkbox" style="width: auto" checked={act.is_blocked === true} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_store_tweak") a.is_blocked = (e.currentTarget as HTMLInputElement).checked; })} /> {t("Blocked")}</label>
                        {:else if act.kind === "set_buff_tweak"}
                          <label class="tiny row">Row <input type="number" min="0" class="mono fb-num" value={act.row} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_buff_tweak") a.row = numOr((e.currentTarget as HTMLInputElement).value, 0); })} /></label>
                          <button type="button" class="mini-btn" disabled={!liveConnected} title={liveConnected ? t("Pick from Running Game") : t("Connect Live Game Inspector ([Lua] DevMode=1) to pick rows")} onclick={() => openPicker("buffs", t("Buffs"), (h) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_buff_tweak") a.row = h.row; }))}>{t("Pick")}</button>
                          <label class="tiny row">MinLvl <input type="number" min="0" max="1000" class="mono fb-num" value={act.min_level ?? ""} placeholder="-" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_buff_tweak") { const raw = (e.currentTarget as HTMLInputElement).value.trim(); a.min_level = raw === "" ? undefined : numOr(raw, 0); } })} /></label>
                          <label class="tiny row">MaxLvl <input type="number" min="0" max="1000" class="mono fb-num" value={act.max_level ?? ""} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_buff_tweak") { const raw = (e.currentTarget as HTMLInputElement).value.trim(); a.max_level = raw === "" ? undefined : numOr(raw, 0); } })} /></label>
                          <label class="tiny row"><input type="checkbox" style="width: auto" checked={act.use_global_timer === true} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_buff_tweak") a.use_global_timer = (e.currentTarget as HTMLInputElement).checked; })} /> {t("Global Timer")}</label>
                        {:else if act.kind === "set_craft_tool_tweak"}
                          <label class="tiny row">Row <input type="number" min="0" class="mono fb-num" value={act.row} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_craft_tool_tweak") a.row = numOr((e.currentTarget as HTMLInputElement).value, 0); })} /></label>
                          <button type="button" class="mini-btn" disabled={!liveConnected} title={liveConnected ? t("Pick from Running Game") : t("Connect Live Game Inspector ([Lua] DevMode=1) to pick rows")} onclick={() => openPicker("craft_tools", t("Craft Tools"), (h) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_craft_tool_tweak") a.row = h.row; }))}>{t("Pick")}</button>
                          <label class="tiny row">FailItem <input type="number" min="0" max="65535" class="mono fb-num" value={act.fail_item_row ?? ""} placeholder="-" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_craft_tool_tweak") { const raw = (e.currentTarget as HTMLInputElement).value.trim(); a.fail_item_row = raw === "" ? undefined : numOr(raw, 0); } })} /></label>
                          <label class="tiny row"><input type="checkbox" style="width: auto" checked={act.is_blocked === true} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_craft_tool_tweak") a.is_blocked = (e.currentTarget as HTMLInputElement).checked; })} /> {t("Blocked")}</label>
                        {:else if act.kind === "set_recipe_tweak"}
                          <label class="tiny row">Row <input type="number" min="0" class="mono fb-num" value={act.row} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_recipe_tweak") a.row = numOr((e.currentTarget as HTMLInputElement).value, 0); })} /></label>
                          <button type="button" class="mini-btn" disabled={!liveConnected} title={liveConnected ? t("Pick from Running Game") : t("Connect Live Game Inspector ([Lua] DevMode=1) to pick rows")} onclick={() => openPicker("recipes", t("Recipes"), (h) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_recipe_tweak") a.row = h.row; }))}>{t("Pick")}</button>
                          <label class="tiny row">Tool <input type="number" min="0" max="65535" class="mono fb-num" value={act.craft_tool_row ?? ""} placeholder="-" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_recipe_tweak") { const raw = (e.currentTarget as HTMLInputElement).value.trim(); a.craft_tool_row = raw === "" ? undefined : numOr(raw, 0); } })} /></label>
                          <label class="tiny row">Mat <input type="number" step="0.05" min="0" max="10" class="mono fb-num" value={act.material_count_scale ?? 0.5} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_recipe_tweak") a.material_count_scale = numOr((e.currentTarget as HTMLInputElement).value, 0.5); })} /></label>
                          <label class="tiny row"><input type="checkbox" style="width: auto" checked={act.apply_enchant_level === true} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_recipe_tweak") a.apply_enchant_level = (e.currentTarget as HTMLInputElement).checked; })} /> {t("Enchant")}</label>
                        {:else if act.kind === "play_audio"}
                          <input class="grow mono" value={act.path} placeholder="sound.wav" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "play_audio") a.path = (e.currentTarget as HTMLInputElement).value; })} />
                          <label class="tiny row">Vol <input type="number" min="0" max="4" step="0.1" class="mono fb-num" value={act.volume ?? 1.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "play_audio") a.volume = numOr((e.currentTarget as HTMLInputElement).value, 1); })} /></label>
                        {:else if act.kind === "pet_summon" || act.kind === "pet_dismiss"}
                          <label class="tiny row">MercNo <input type="number" min="1" class="mono fb-num-lg" value={act.mercenary_no} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "pet_summon" || a.kind === "pet_dismiss") a.mercenary_no = Math.max(1, numOr((e.currentTarget as HTMLInputElement).value, 1)); })} /></label>
                        {:else if act.kind === "close_ui_panel"}
                          <input class="grow mono" value={act.panel_name} placeholder="(active panel)" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "close_ui_panel") a.panel_name = (e.currentTarget as HTMLInputElement).value; })} />
                        {:else if act.kind === "add_hook"}
                          <select value={act.channel} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "add_hook") a.channel = (e.currentTarget as HTMLSelectElement).value; })}>
                            {#each HOOK_CHANNEL_LIST as ch}<option value={ch}>{ch}</option>{/each}
                          </select>
                          {#if act.channel === "on_damage"}
                            <select value={act.target ?? "dealt"} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "add_hook") a.target = (e.currentTarget as HTMLSelectElement).value as "dealt" | "taken"; })}>
                              <option value="dealt">dealt</option>
                              <option value="taken">taken</option>
                            </select>
                          {/if}
                          <label class="tiny row">x <input type="number" step="0.05" class="mono fb-num" value={act.mult} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "add_hook") a.mult = numOr((e.currentTarget as HTMLInputElement).value, 1); })} /></label>
                          <label class="tiny row">+ <input type="number" step="0.05" class="mono fb-num" value={act.add} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "add_hook") a.add = numOr((e.currentTarget as HTMLInputElement).value, 0); })} /></label>
                          <label class="tiny row" title={t("Hook chain priority (-1000..1000)")}>P <input type="number" min="-1000" max="1000" step="1" class="mono fb-num-sm" value={act.priority} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "add_hook") a.priority = numOr((e.currentTarget as HTMLInputElement).value, 0); })} /></label>
                        {:else if act.kind === "set_weather"}
                          <label class="tiny row">Rain <input type="number" min="0" max="1" step="0.1" class="mono fb-num" value={act.rain} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_weather") a.rain = numOr((e.currentTarget as HTMLInputElement).value, 0); })} /></label>
                          <label class="tiny row">Snow <input type="number" min="0" max="1" step="0.1" class="mono fb-num" value={act.snow} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_weather") a.snow = numOr((e.currentTarget as HTMLInputElement).value, 0); })} /></label>
                          <label class="tiny row">Cloud <input type="number" min="0" max="1" step="0.1" class="mono fb-num" value={act.cloud} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_weather") a.cloud = numOr((e.currentTarget as HTMLInputElement).value, 0); })} /></label>
                          <label class="tiny row">Fog <input type="number" min="0" max="1" step="0.05" class="mono fb-num" value={act.fog ?? 0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_weather") a.fog = numOr((e.currentTarget as HTMLInputElement).value, 0); })} /></label>
                          <label class="tiny row">Sun <input type="number" min="0.1" max="2.0" step="0.05" class="mono fb-num" value={act.sun_brightness ?? 1.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_weather") a.sun_brightness = numOr((e.currentTarget as HTMLInputElement).value, 1.0); })} /></label>
                        {:else if act.kind === "apply_appearance_preset"}
                          <label class="tiny row">Part <input type="number" class="mono fb-num" value={act.part_key} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "apply_appearance_preset") a.part_key = Number((e.currentTarget as HTMLInputElement).value) || 0; })} /></label>
                          <select value={String(act.mode)} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "apply_appearance_preset") a.mode = Number((e.currentTarget as HTMLSelectElement).value) as -1 | 0 | 1; })}>
                            <option value="-1">Default (-1)</option>
                            <option value="0">Hide (0)</option>
                            <option value="1">Show (1)</option>
                          </select>
                        {:else if act.kind === "set_input_capture"}
                          <label class="tiny row"><input type="checkbox" style="width: auto" checked={act.keyboard} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_input_capture") a.keyboard = (e.currentTarget as HTMLInputElement).checked; })} /> KB</label>
                          <label class="tiny row"><input type="checkbox" style="width: auto" checked={act.mouse} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_input_capture") a.mouse = (e.currentTarget as HTMLInputElement).checked; })} /> Mouse</label>
                          <label class="tiny row"><input type="checkbox" style="width: auto" checked={act.camera} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_input_capture") a.camera = (e.currentTarget as HTMLInputElement).checked; })} /> Cam</label>
                        {:else if act.kind === "spawn_vfx"}
                          <input class="grow mono" value={act.path} placeholder="effect/weapon/fire_blade_aura.level.effect" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "spawn_vfx") a.path = (e.currentTarget as HTMLInputElement).value; })} />
                          <input class="mono fb-id-inp" value={act.tag ?? ""} placeholder="tag" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "spawn_vfx") a.tag = (e.currentTarget as HTMLInputElement).value; })} />
                          <label class="tiny row"><input type="checkbox" style="width: auto" checked={act.attach_player !== false} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "spawn_vfx") a.attach_player = (e.currentTarget as HTMLInputElement).checked; })} /> {t("Attach to player")}</label>
                          {#if act.attach_player !== false}
                            <input class="mono fb-id-inp" value={act.socket ?? ""} placeholder="Weapon_R" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "spawn_vfx") a.socket = (e.currentTarget as HTMLInputElement).value; })} />
                          {/if}
                          <label class="tiny row">{act.attach_player !== false ? t("Offset") : t("Pos")}
                            <input type="number" step="0.1" class="mono fb-num-sm" value={act.offset_x ?? 0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "spawn_vfx") a.offset_x = Number((e.currentTarget as HTMLInputElement).value) || 0; })} />
                            <input type="number" step="0.1" class="mono fb-num-sm" value={act.offset_y ?? 0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "spawn_vfx") a.offset_y = Number((e.currentTarget as HTMLInputElement).value) || 0; })} />
                            <input type="number" step="0.1" class="mono fb-num-sm" value={act.offset_z ?? 0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "spawn_vfx") a.offset_z = Number((e.currentTarget as HTMLInputElement).value) || 0; })} />
                          </label>
                          <label class="tiny row">Rot
                            <input type="number" step="5" class="mono fb-num-sm" value={act.rx ?? 0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "spawn_vfx") a.rx = Number((e.currentTarget as HTMLInputElement).value) || 0; })} />
                            <input type="number" step="5" class="mono fb-num-sm" value={act.ry ?? 0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "spawn_vfx") a.ry = Number((e.currentTarget as HTMLInputElement).value) || 0; })} />
                            <input type="number" step="5" class="mono fb-num-sm" value={act.rz ?? 0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "spawn_vfx") a.rz = Number((e.currentTarget as HTMLInputElement).value) || 0; })} />
                          </label>
                          <label class="tiny row">{t("Scale")} <input type="number" min="0.01" max="50" step="0.1" class="mono fb-num-sm" value={act.scale ?? 1.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "spawn_vfx") a.scale = Number((e.currentTarget as HTMLInputElement).value) || 1.0; })} /></label>
                          <label class="tiny row">{t("Speed")} <input type="number" min="0" max="100" step="0.1" class="mono fb-num-sm" value={act.speed ?? ""} placeholder="1.0" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "spawn_vfx") { const raw = (e.currentTarget as HTMLInputElement).value.trim(); a.speed = raw === "" ? undefined : Number(raw); } })} /></label>
                          <select value={act.looping == null ? "auto" : (act.looping ? "yes" : "no")} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "spawn_vfx") { const v = (e.currentTarget as HTMLSelectElement).value; a.looping = v === "auto" ? undefined : v === "yes"; } })}>
                            <option value="auto">{t("Loop: auto")}</option>
                            <option value="yes">{t("Loop: on")}</option>
                            <option value="no">{t("Loop: off")}</option>
                          </select>
                          <label class="tiny row">s <input type="number" min="0" max="3600" step="0.5" class="mono fb-num-sm" value={act.duration ?? ""} placeholder="0" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "spawn_vfx") { const raw = (e.currentTarget as HTMLInputElement).value.trim(); a.duration = raw === "" ? undefined : Number(raw); } })} /></label>
                        {:else if act.kind === "vfx_playback"}
                          <input class="mono fb-id-inp" value={act.tag} placeholder="tag" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "vfx_playback") a.tag = (e.currentTarget as HTMLInputElement).value; })} />
                          <select value={act.op} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "vfx_playback") a.op = (e.currentTarget as HTMLSelectElement).value as "set_speed" | "pause" | "resume" | "restart" | "set_looping" | "stop"; })}>
                            <option value="set_speed">{t("Set Speed")}</option>
                            <option value="pause">{t("Pause")}</option>
                            <option value="resume">{t("Resume")}</option>
                            <option value="restart">{t("Restart")}</option>
                            <option value="set_looping">{t("Set Looping")}</option>
                            <option value="stop">{t("Stop")}</option>
                          </select>
                          {#if act.op === "set_speed"}
                            <input type="number" min="0" max="100" step="0.1" class="mono fb-num-sm" value={act.speed ?? 1.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "vfx_playback") a.speed = Number((e.currentTarget as HTMLInputElement).value) || 0; })} />
                          {:else if act.op === "set_looping"}
                            <label class="tiny row"><input type="checkbox" style="width: auto" checked={act.looping === true} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "vfx_playback") a.looping = (e.currentTarget as HTMLInputElement).checked; })} /> {t("Looping")}</label>
                          {/if}
                        {:else if act.kind === "spawn_beam_vfx"}
                          <input class="grow mono" value={act.path} placeholder="effect/magic/lightning_arc.action.effect" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "spawn_beam_vfx") a.path = (e.currentTarget as HTMLInputElement).value; })} />
                          <input class="mono fb-id-inp" value={act.tag ?? ""} placeholder="tag" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "spawn_beam_vfx") a.tag = (e.currentTarget as HTMLInputElement).value; })} />
                          <input class="mono fb-id-inp" value={act.source_socket ?? ""} placeholder="Bip01_R_Hand" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "spawn_beam_vfx") a.source_socket = (e.currentTarget as HTMLInputElement).value; })} />
                          <select value={act.target_mode} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "spawn_beam_vfx") a.target_mode = (e.currentTarget as HTMLSelectElement).value as "target_or_nearby" | "nearby"; })}>
                            <option value="target_or_nearby">{t("Target or nearby")}</option>
                            <option value="nearby">{t("Nearby actor")}</option>
                          </select>
                          <input class="mono fb-id-inp" value={act.target_socket ?? ""} placeholder="Bip01_Spine2" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "spawn_beam_vfx") a.target_socket = (e.currentTarget as HTMLInputElement).value; })} />
                          <label class="tiny row">m <input type="number" min="1" max="200" step="1" class="mono fb-num-sm" value={act.max_range ?? 25} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "spawn_beam_vfx") a.max_range = Number((e.currentTarget as HTMLInputElement).value) || 25; })} /></label>
                          <label class="tiny row">{t("Scale")} <input type="number" min="0.01" max="50" step="0.1" class="mono fb-num-sm" value={act.scale ?? 1.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "spawn_beam_vfx") a.scale = Number((e.currentTarget as HTMLInputElement).value) || 1.0; })} /></label>
                          <label class="tiny row">s <input type="number" min="0" max="3600" step="0.5" class="mono fb-num-sm" value={act.duration ?? ""} placeholder="0" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "spawn_beam_vfx") { const raw = (e.currentTarget as HTMLInputElement).value.trim(); a.duration = raw === "" ? undefined : Number(raw); } })} /></label>
                        {:else if act.kind === "raycast_vfx"}
                          <select value={act.mode} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "raycast_vfx") a.mode = (e.currentTarget as HTMLSelectElement).value as "dir" | "segment"; })}>
                            <option value="dir">{t("Directed ray")}</option>
                            <option value="segment">{t("Segment ray")}</option>
                          </select>
                          <select value={act.origin_mode} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "raycast_vfx") a.origin_mode = (e.currentTarget as HTMLSelectElement).value as "player_aim" | "camera" | "custom"; })}>
                            <option value="player_aim">{t("Player aim")}</option>
                            <option value="camera">{t("Camera")}</option>
                            <option value="custom">{t("Custom XYZ")}</option>
                          </select>
                          {#if !(act.mode === "segment" && act.origin_mode === "custom")}
                            <label class="tiny row">m <input type="number" min="0.1" max="1000" step="1" class="mono fb-num-sm" value={act.max_dist ?? 30} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "raycast_vfx") a.max_dist = Number((e.currentTarget as HTMLInputElement).value) || 30; })} /></label>
                          {/if}
                          <label class="tiny row">L <input type="number" min="0" max="511" step="1" class="mono fb-num-sm" value={act.layer ?? ""} placeholder="auto" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "raycast_vfx") { const raw = (e.currentTarget as HTMLInputElement).value.trim(); a.layer = raw === "" ? undefined : Number(raw); } })} /></label>
                          {#if act.origin_mode === "custom"}
                            <label class="tiny row">O
                              <input type="number" step="0.5" class="mono fb-num-sm" value={act.ox ?? 0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "raycast_vfx") a.ox = Number((e.currentTarget as HTMLInputElement).value) || 0; })} />
                              <input type="number" step="0.5" class="mono fb-num-sm" value={act.oy ?? 0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "raycast_vfx") a.oy = Number((e.currentTarget as HTMLInputElement).value) || 0; })} />
                              <input type="number" step="0.5" class="mono fb-num-sm" value={act.oz ?? 0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "raycast_vfx") a.oz = Number((e.currentTarget as HTMLInputElement).value) || 0; })} />
                            </label>
                            {#if act.mode === "segment"}
                              <label class="tiny row">E
                                <input type="number" step="0.5" class="mono fb-num-sm" value={act.x2 ?? 0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "raycast_vfx") a.x2 = Number((e.currentTarget as HTMLInputElement).value) || 0; })} />
                                <input type="number" step="0.5" class="mono fb-num-sm" value={act.y2 ?? 0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "raycast_vfx") a.y2 = Number((e.currentTarget as HTMLInputElement).value) || 0; })} />
                                <input type="number" step="0.5" class="mono fb-num-sm" value={act.z2 ?? 10} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "raycast_vfx") a.z2 = Number((e.currentTarget as HTMLInputElement).value) || 0; })} />
                              </label>
                            {:else}
                              <label class="tiny row">D
                                <input type="number" step="0.1" class="mono fb-num-sm" value={act.dx ?? 0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "raycast_vfx") a.dx = Number((e.currentTarget as HTMLInputElement).value) || 0; })} />
                                <input type="number" step="0.1" class="mono fb-num-sm" value={act.dy ?? 0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "raycast_vfx") a.dy = Number((e.currentTarget as HTMLInputElement).value) || 0; })} />
                                <input type="number" step="0.1" class="mono fb-num-sm" value={act.dz ?? 1} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "raycast_vfx") a.dz = Number((e.currentTarget as HTMLInputElement).value) || 0; })} />
                              </label>
                            {/if}
                          {/if}
                          <input class="grow mono" value={act.travel_effect ?? ""} placeholder={t("Travel .effect (optional)")} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "raycast_vfx") a.travel_effect = (e.currentTarget as HTMLInputElement).value; })} />
                          <input class="grow mono" value={act.impact_effect ?? ""} placeholder={t("Impact .effect (optional)")} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "raycast_vfx") a.impact_effect = (e.currentTarget as HTMLInputElement).value; })} />
                          <label class="tiny row">{t("Scale")} <input type="number" min="0.01" max="50" step="0.1" class="mono fb-num-sm" value={act.scale ?? 1.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "raycast_vfx") a.scale = Number((e.currentTarget as HTMLInputElement).value) || 1.0; })} /></label>
                          <label class="tiny row">s <input type="number" min="0" max="3600" step="0.5" class="mono fb-num-sm" value={act.duration ?? ""} placeholder="0" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "raycast_vfx") { const raw = (e.currentTarget as HTMLInputElement).value.trim(); a.duration = raw === "" ? undefined : Number(raw); } })} /></label>
                        {:else if act.kind === "combat_hitstop"}
                          <label class="tiny row">ms <input type="number" min="10" max="2000" step="10" class="mono fb-num-md" value={act.duration_ms} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "combat_hitstop") a.duration_ms = Number((e.currentTarget as HTMLInputElement).value) || 80; })} /></label>
                          <label class="tiny row">{t("Scale")} <input type="number" min="0.01" max="1" step="0.01" class="mono fb-num-sm" value={act.scale ?? 0.08} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "combat_hitstop") a.scale = Number((e.currentTarget as HTMLInputElement).value) || 0.08; })} /></label>
                        {:else if act.kind === "apply_buff"}
                          <label class="tiny row">Row <input type="number" min="0" max="65534" class="mono fb-num" value={act.buff_row} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "apply_buff") a.buff_row = Number((e.currentTarget as HTMLInputElement).value) || 0; })} /></label>
                          <button type="button" class="mini-btn" disabled={!liveConnected} title={liveConnected ? t("Pick from Running Game") : t("Connect Live Game Inspector ([Lua] DevMode=1) to pick rows")} onclick={() => openPicker("buffs", t("Buffs"), (h) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "apply_buff") a.buff_row = h.row; }))}>{t("Pick")}</button>
                          <label class="tiny row">ms <input type="number" min="0" max="86400000" step="500" class="mono fb-num-lg" value={act.duration_ms ?? 5000} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "apply_buff") a.duration_ms = numOr((e.currentTarget as HTMLInputElement).value, 0); })} /></label>
                          <label class="tiny row">Skill <input type="number" min="0" max="65534" class="mono fb-num" value={act.skill_row ?? ""} placeholder="-" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "apply_buff") { const raw = (e.currentTarget as HTMLInputElement).value.trim(); a.skill_row = raw === "" ? undefined : Number(raw); } })} /></label>
                        {:else if act.kind === "remove_buff"}
                          <label class="tiny row">UID <input type="number" min="1" class="mono fb-num-lg" value={act.uid} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "remove_buff") a.uid = Number((e.currentTarget as HTMLInputElement).value) || 1; })} /></label>
                        {:else if act.kind === "combat_stat_bonus"}
                          <label class="tiny row">ID <input type="number" min="0" max="65534" class="mono fb-num" value={act.stat_id} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "combat_stat_bonus") a.stat_id = numOr((e.currentTarget as HTMLInputElement).value, 0); })} /></label>
                          <label class="tiny row">+/- <input type="number" step="1000" class="mono fb-num-lg" value={act.delta} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "combat_stat_bonus") a.delta = numOr((e.currentTarget as HTMLInputElement).value, 0); })} /></label>
                        {:else if act.kind === "add_groggy"}
                          <label class="tiny row">+/- <input type="number" step="10" class="mono fb-num" value={act.amount} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "add_groggy") a.amount = numOr((e.currentTarget as HTMLInputElement).value, 0); })} /></label>
                        {:else if act.kind === "apply_impulse"}
                          <label class="tiny row">XYZ
                            <input type="number" step="0.1" class="mono fb-num-sm" value={act.vx} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "apply_impulse") a.vx = numOr((e.currentTarget as HTMLInputElement).value, 0); })} />
                            <input type="number" step="0.1" class="mono fb-num-sm" value={act.vy} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "apply_impulse") a.vy = numOr((e.currentTarget as HTMLInputElement).value, 0); })} />
                            <input type="number" step="0.1" class="mono fb-num-sm" value={act.vz} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "apply_impulse") a.vz = numOr((e.currentTarget as HTMLInputElement).value, 0); })} />
                          </label>
                          <label class="tiny row">x <input type="number" min="0" max="100" step="0.5" class="mono fb-num-sm" value={act.scalar ?? 1.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "apply_impulse") a.scalar = numOr((e.currentTarget as HTMLInputElement).value, 1); })} /></label>
                        {:else if act.kind === "play_wwise_event"}
                          <input class="grow mono" value={act.event_name} placeholder="Play_UI_Confirm" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "play_wwise_event") a.event_name = (e.currentTarget as HTMLInputElement).value; })} />
                          <button type="button" class="mini-btn" disabled={!liveConnected} title={liveConnected ? t("Pick from Running Game") : t("Connect Live Game Inspector ([Lua] DevMode=1) to pick rows")} onclick={() => openPicker("audio_observed", t("Wwise Audio Events"), (h) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "play_wwise_event") a.event_name = h.internal_name || h.display_name || String(h.event_id ?? h.key); }))}>{t("Pick")}</button>
                        {:else if act.kind === "set_resolution_scale"}
                          <label class="tiny row">{t("Scale")} <input type="number" min="0.25" max="2" step="0.05" class="mono fb-num-sm" value={act.scale} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_resolution_scale") a.scale = Number((e.currentTarget as HTMLInputElement).value) || 1; })} /></label>
                        {:else if act.kind === "set_camera_rig"}
                          <label class="tiny row">Dist <input type="number" min="0.25" max="4" step="0.05" class="mono fb-num-sm" value={act.distance_scale ?? 1.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_camera_rig") a.distance_scale = numOr((e.currentTarget as HTMLInputElement).value, 1); })} /></label>
                          <label class="tiny row">Yaw <input type="number" min="0.1" max="5" step="0.05" class="mono fb-num-sm" value={act.yaw_speed ?? 1.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_camera_rig") a.yaw_speed = numOr((e.currentTarget as HTMLInputElement).value, 1); })} /></label>
                          <label class="tiny row">Pitch <input type="number" min="0.1" max="5" step="0.05" class="mono fb-num-sm" value={act.pitch_speed ?? 1.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_camera_rig") a.pitch_speed = numOr((e.currentTarget as HTMLInputElement).value, 1); })} /></label>
                          <label class="tiny row"><input type="checkbox" style="width: auto" checked={act.camera_shake !== false} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_camera_rig") a.camera_shake = (e.currentTarget as HTMLInputElement).checked; })} /> {t("Shake")}</label>
                        {:else if act.kind === "set_gamepad_camera"}
                          <label class="tiny row">SensX <input type="number" min="0.1" max="5" step="0.05" class="mono fb-num-sm" value={act.sensitivity_x ?? 1.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_gamepad_camera") a.sensitivity_x = numOr((e.currentTarget as HTMLInputElement).value, 1); })} /></label>
                          <label class="tiny row">SensY <input type="number" min="0.1" max="5" step="0.05" class="mono fb-num-sm" value={act.sensitivity_y ?? 1.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_gamepad_camera") a.sensitivity_y = numOr((e.currentTarget as HTMLInputElement).value, 1); })} /></label>
                          <label class="tiny row">DZ <input type="number" min="0" max="0.6" step="0.01" class="mono fb-num-sm" value={act.inner_deadzone ?? 0.15} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_gamepad_camera") a.inner_deadzone = numOr((e.currentTarget as HTMLInputElement).value, 0.15); })} /></label>
                          <label class="tiny row">Curve <input type="number" min="0.25" max="4" step="0.05" class="mono fb-num-sm" value={act.curve ?? 1.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_gamepad_camera") a.curve = numOr((e.currentTarget as HTMLInputElement).value, 1); })} /></label>
                        {:else if act.kind === "set_hud_letterbox"}
                          <label class="tiny row"><input type="checkbox" style="width: auto" checked={act.enabled} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_hud_letterbox") a.enabled = (e.currentTarget as HTMLInputElement).checked; })} /> {t("Enabled")}</label>
                          <label class="tiny row">{t("Scale")} <input type="number" min="0" max="4" step="0.05" class="mono fb-num-sm" value={act.scale ?? 1.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_hud_letterbox") a.scale = numOr((e.currentTarget as HTMLInputElement).value, 1); })} /></label>
                        {:else if act.kind === "set_hud_element"}
                          <input class="grow mono" value={act.name} placeholder="MiniMapPanel" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_hud_element") a.name = (e.currentTarget as HTMLInputElement).value; })} />
                          <label class="tiny row"><input type="checkbox" style="width: auto" checked={act.visible} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_hud_element") a.visible = (e.currentTarget as HTMLInputElement).checked; })} /> {t("Visible")}</label>
                        {:else if act.kind === "set_blood"}
                          <label class="tiny row">Decal <input type="number" min="0.05" max="100" step="0.5" class="mono fb-num-sm" value={act.decal_lifetime_scale ?? 1.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_blood") a.decal_lifetime_scale = numOr((e.currentTarget as HTMLInputElement).value, 1); })} /></label>
                          <label class="tiny row">Splat <input type="number" min="0.05" max="10" step="0.1" class="mono fb-num-sm" value={act.splatter_scale ?? 1.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_blood") a.splatter_scale = numOr((e.currentTarget as HTMLInputElement).value, 1); })} /></label>
                          <label class="tiny row">Pool <input type="number" min="0.05" max="10" step="0.1" class="mono fb-num-sm" value={act.pool_scale ?? 1.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_blood") a.pool_scale = numOr((e.currentTarget as HTMLInputElement).value, 1); })} /></label>
                          <label class="tiny row">PoolLife <input type="number" min="0.1" max="30" step="0.5" class="mono fb-num-sm" value={act.pool_lifetime_scale ?? 1.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_blood") a.pool_lifetime_scale = numOr((e.currentTarget as HTMLInputElement).value, 1); })} /></label>
                          <label class="tiny row">MaxBody <input type="number" min="6" max="32" step="1" class="mono fb-num-sm" value={act.max_body_decals ?? 6} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_blood") a.max_body_decals = Math.max(6, Math.min(32, Math.round(numOr((e.currentTarget as HTMLInputElement).value, 6)))); })} /></label>
                          <label class="tiny row">Drops <input type="number" min="0.05" max="20" step="0.1" class="mono fb-num-sm" value={act.droplet_count_scale ?? 1.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_blood") a.droplet_count_scale = numOr((e.currentTarget as HTMLInputElement).value, 1); })} /></label>
                          <label class="tiny row">Wet <input type="number" min="0.05" max="100" step="0.25" class="mono fb-num-sm" value={act.wetness_duration_scale ?? 1.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_blood") a.wetness_duration_scale = numOr((e.currentTarget as HTMLInputElement).value, 1); })} /></label>
                          <label class="tiny row"><input type="checkbox" style="width: auto" checked={act.decal_all_surfaces === true} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_blood") a.decal_all_surfaces = (e.currentTarget as HTMLInputElement).checked; })} /> AllSurf</label>
                        {:else if act.kind === "set_destruction"}
                          <label class="tiny row"><input type="checkbox" style="width: auto" checked={act.persistent === true} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_destruction") a.persistent = (e.currentTarget as HTMLInputElement).checked; })} /> {t("Persistent")}</label>
                          <label class="tiny row">Life <input type="number" min="0.05" max="100" step="0.5" class="mono fb-num-sm" value={act.lifetime_scale ?? 1.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_destruction") a.lifetime_scale = numOr((e.currentTarget as HTMLInputElement).value, 1); })} /></label>
                          <label class="tiny row">Max <input type="number" min="100" max="10000000" step="1000" class="mono fb-num-lg" value={act.max_pieces ?? 100000} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_destruction") a.max_pieces = Math.max(100, Math.round(numOr((e.currentTarget as HTMLInputElement).value, 100000))); })} /></label>
                          <label class="tiny row">Frag <input type="number" min="0" max="10" step="1" class="mono fb-num-sm" value={act.fragility ?? 0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_destruction") a.fragility = Math.max(0, Math.min(10, Math.round(numOr((e.currentTarget as HTMLInputElement).value, 0)))); })} /></label>
                          <label class="tiny row"><input type="checkbox" style="width: auto" checked={act.easy_shatter === true} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_destruction") a.easy_shatter = (e.currentTarget as HTMLInputElement).checked; })} /> Shatter</label>
                          <label class="tiny row">WGrav <input type="number" min="0" max="5" step="0.1" class="mono fb-num-sm" value={act.world_gravity_scale ?? 1.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_destruction") a.world_gravity_scale = numOr((e.currentTarget as HTMLInputElement).value, 1); })} /></label>
                        {:else if act.kind === "set_npc_collision"}
                          <label class="tiny row"><input type="checkbox" style="width: auto" checked={act.enabled} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_npc_collision") a.enabled = (e.currentTarget as HTMLInputElement).checked; })} /> {t("Enabled")}</label>
                        {:else if act.kind === "set_ragdoll_tuning"}
                          <label class="tiny row"><input type="checkbox" style="width: auto" checked={act.instant_free_fall === true} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_ragdoll_tuning") a.instant_free_fall = (e.currentTarget as HTMLInputElement).checked; })} /> {t("Instant Free-Fall")}</label>
                          <label class="tiny row"><input type="checkbox" style="width: auto" checked={act.never_freeze === true} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_ragdoll_tuning") a.never_freeze = (e.currentTarget as HTMLInputElement).checked; })} /> NeverFreeze</label>
                          <label class="tiny row"><input type="checkbox" style="width: auto" checked={act.unclamp_speed === true} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_ragdoll_tuning") a.unclamp_speed = (e.currentTarget as HTMLInputElement).checked; })} /> Unclamp</label>
                          <label class="tiny row">Stiff <input type="number" min="0" max="1" step="0.05" class="mono fb-num-sm" value={act.motor_stiffness ?? 1.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_ragdoll_tuning") a.motor_stiffness = Math.max(0, Math.min(1, numOr((e.currentTarget as HTMLInputElement).value, 1))); })} /></label>
                          <label class="tiny row">Launch <input type="number" min="0" max="50" step="0.2" class="mono fb-num-sm" value={act.death_launch_scale ?? 1.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_ragdoll_tuning") a.death_launch_scale = numOr((e.currentTarget as HTMLInputElement).value, 1); })} /></label>
                          <label class="tiny row">RGrav <input type="number" min="-5" max="10" step="0.1" class="mono fb-num-sm" value={act.gravity_factor ?? 1.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_ragdoll_tuning") a.gravity_factor = numOr((e.currentTarget as HTMLInputElement).value, 1); })} /></label>
                          <label class="tiny row">Imp <input type="number" min="0" max="10" step="0.1" class="mono fb-num-sm" value={act.impulse_scale ?? 1.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_ragdoll_tuning") a.impulse_scale = Math.max(0, Math.min(10, numOr((e.currentTarget as HTMLInputElement).value, 1))); })} /></label>
                          <label class="tiny row">Life(s) <input type="number" min="1" max="3600" step="10" class="mono fb-num-sm" value={act.corpse_lifetime_sec ?? 10.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "set_ragdoll_tuning") a.corpse_lifetime_sec = Math.max(1, Math.min(3600, numOr((e.currentTarget as HTMLInputElement).value, 10))); })} /></label>
                        {:else if act.kind === "trigger_ragdoll"}
                          <label class="tiny row">Preset <select value={typeof act.preset === "string" ? act.preset : act.preset_id != null ? String(act.preset_id) : "dynamic"} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "trigger_ragdoll") { a.preset = (e.currentTarget as HTMLSelectElement).value as any; delete a.preset_id; } })}>
                            {#each RAGDOLL_PRESET_OPTIONS as rp}<option value={rp.value}>{rp.label}</option>{/each}
                          </select></label>
                          <label class="tiny row">Dur(s) <input type="number" min="0" max="600" step="0.5" class="mono fb-num-sm" value={act.duration_sec ?? ""} placeholder="stay" oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "trigger_ragdoll") { const raw = (e.currentTarget as HTMLInputElement).value.trim(); a.duration_sec = raw === "" ? undefined : Math.max(0, Math.min(600, numOr(raw, 0))); } })} /></label>
                        {:else if act.kind === "weather_preset"}
                          <select value={act.preset} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "weather_preset") a.preset = (e.currentTarget as HTMLSelectElement).value as WeatherPresetKey; })}>
                            {#each WEATHER_PRESET_OPTIONS as wp}<option value={wp.value}>{wp.label}</option>{/each}
                          </select>
                        {:else if act.kind === "toggle_godmode"}
                          <label class="tiny row"><input type="checkbox" style="width: auto" checked={act.enabled} onchange={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "toggle_godmode") a.enabled = (e.currentTarget as HTMLInputElement).checked; })} /> {t("Enable God Mode")}</label>
                        {:else if act.kind === "auto_eat_check"}
                          <label class="tiny row">Row <input type="number" min="0" class="mono fb-num" value={act.item_row} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "auto_eat_check") a.item_row = numOr((e.currentTarget as HTMLInputElement).value, 1980); })} /></label>
                          <button type="button" class="mini-btn" disabled={!liveConnected} title={liveConnected ? t("Pick from Running Game") : t("Connect Live Game Inspector ([Lua] DevMode=1) to pick rows")} onclick={() => openPicker("items", t("Food / Consumable Items"), (h) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "auto_eat_check") a.item_row = h.row; }))}>{t("Pick")}</button>
                          <label class="tiny row">HP&lt;=% <input type="number" min="5" max="95" step="5" class="mono fb-num-sm" value={act.threshold_pct} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "auto_eat_check") a.threshold_pct = numOr((e.currentTarget as HTMLInputElement).value, 45); })} /></label>
                          <label class="tiny row">CD(s) <input type="number" min="0.5" max="60" step="0.5" class="mono fb-num-sm" value={act.cooldown_sec ?? 3.0} oninput={(e) => commit((d) => { const a = d.rules[ri].actions[ai]; if (a.kind === "auto_eat_check") a.cooldown_sec = numOr((e.currentTarget as HTMLInputElement).value, 3.0); })} /></label>
                        {/if}
                        <button class="icon-btn" onclick={() => commit((d) => { d.rules[ri].actions.splice(ai, 1); })}><Icon name="x" size={12} /></button>
                      </div>
                    {/each}
                    <button class="mini-btn self-start" onclick={() => commit((d) => { d.rules[ri].actions.push(defaultAction("set_gameplay")); })}>+ {t("Action")}</button>
                  </div>
                </div>
              {/if}
            </div>
          {/each}
        </div>
      </div>

      {#if showPreview && compiled}
        <div class="fb-preview">
          <div class="fb-sec-head">
            <span>{t("Generated main.lua")}</span>
            <CopyButton text={compiled.lua} />
          </div>
          <pre class="mono fb-code"><code>{@html highlightLua(compiled.lua)}</code></pre>
        </div>
      {/if}
    </div>
  {/if}
  <LiveGamePicker
    open={pickerOpen}
    table={pickerTable}
    title={pickerTitle}
    onSelect={(hit) => pickerOnSelect(hit)}
    onClose={() => (pickerOpen = false)}
  />
</div>

<style>
  .fb-wrap { display: flex; flex-direction: column; flex: 1; min-width: 0; width: 100%; height: 100%; min-height: 0; background: var(--bg); container-type: inline-size; }
  .fb-bar { display: flex; justify-content: space-between; align-items: center; gap: 10px; padding: 8px 12px; border-bottom: 1px solid var(--line); background: var(--side); flex-wrap: wrap; }
  .fb-err { margin: 12px; padding: 10px; border: 1px solid var(--fail); border-radius: var(--radius-sm); font-size: 12.5px; }
  .fb-warn { margin: 8px 12px 0; padding: 8px 10px; border-left: 3px solid var(--warn); background: var(--surface); font-size: 12px; }
  .fb-body { display: flex; flex: 1; min-height: 0; min-width: 0; overflow: hidden; }
  .fb-editor { flex: 1; min-width: 0; overflow: auto; padding: 10px 12px; display: grid; gap: 10px; align-content: start; }
  .fb-preview { width: clamp(280px, 40%, 560px); min-width: 0; flex: none; border-left: 1px solid var(--line); background: var(--side); display: flex; flex-direction: column; padding: 10px; overflow: hidden; }
  @container (max-width: 780px) {
    .fb-body { flex-direction: column; overflow: auto; }
    .fb-editor { overflow: visible; flex: none; }
    .fb-preview { width: 100%; max-width: none; border-left: none; border-top: 1px solid var(--line); max-height: 360px; }
  }
  .fb-code { flex: 1; overflow: auto; margin: 0; font-size: 11.5px; line-height: 1.48; white-space: pre-wrap; word-break: break-word; background: var(--bg); border: 1px solid var(--line); border-radius: var(--radius-sm); padding: 8px 10px; }
  .fb-code code { background: transparent; padding: 0; border-radius: 0; font: inherit; color: inherit; }
  .fb-sec { border: 1px solid var(--line); border-radius: var(--radius); padding: 10px 12px; background: var(--surface); min-width: 0; }
  .fb-sec-head { display: flex; justify-content: space-between; align-items: center; gap: 8px; margin-bottom: 8px; font-weight: 600; font-size: 12.5px; flex-wrap: wrap; }
  .fb-title-lbl { flex: 1 1 200px; max-width: 360px; }
  .fb-ctrl-row { display: flex; align-items: center; gap: 6px; padding: 5px 0; border-top: 1px solid var(--line); flex-wrap: wrap; }
  .fb-ctrl-row input:not([type="checkbox"]) { min-height: 24px; padding: 2px 6px; font-size: 12px; }
  .fb-rule { border: 1px solid var(--line2); border-radius: var(--radius-sm); padding: 9px 10px; margin-bottom: 8px; background: var(--bg); display: grid; gap: 7px; min-width: 0; }
  .fb-rule.disabled { opacity: 0.6; }
  .fb-rule-head { display: flex; align-items: center; gap: 8px; }
  .fb-rule-name { font-weight: 600; min-height: 24px; padding: 2px 7px; font-size: 12.5px; }
  .fb-stage { display: flex; align-items: flex-start; gap: 8px; min-width: 0; }
  .fb-stage > .grow, .fb-list.grow { min-width: 0; }
  .fb-stage select { width: auto; max-width: 100%; min-height: 24px; padding: 2px 7px; font-size: 12px; }
  .fb-stage input:not([type="checkbox"]) { min-height: 24px; padding: 2px 6px; font-size: 12px; }
  .fb-num-sm { width: 68px; text-align: right; flex: none; }
  .fb-num { width: 80px; text-align: right; flex: none; }
  .fb-num-md { width: 92px; text-align: right; flex: none; }
  .fb-num-lg { width: 108px; text-align: right; flex: none; }
  .fb-id-inp { width: 112px; min-width: 96px; max-width: 100%; }
  .stage-tag { width: 46px; flex: none; text-align: center; font: 700 10.5px var(--mono); padding: 4px 0; border-radius: var(--radius-sm); background: var(--surface); border: 1px solid var(--line); }
  .stage-tag.when { color: var(--accent); }
  .stage-tag.iftag { color: var(--warn); }
  .stage-tag.then { color: var(--ok); }
  .fb-list { display: grid; gap: 5px; }
  .fb-chip { background: var(--surface); border: 1px solid var(--line); border-radius: var(--radius-sm); padding: 4px 8px; min-width: 0; }
  .fb-chip .icon-btn { margin-left: auto; }
  .row { display: flex; align-items: center; gap: 6px; flex-wrap: wrap; min-width: 0; }
  .grow { flex: 1 1 120px; min-width: 0; }
  .tiny { font-size: 11.5px; }
  .mini-btn { padding: 3px 8px; font-size: 11.5px; }
  .self-start { justify-self: start; }
  .icon-btn { all: unset; cursor: pointer; padding: 3px; color: var(--muted); }
  .icon-btn:hover { color: var(--fail); }
  .hud-canvas {
    position: relative;
    width: 100%;
    aspect-ratio: 16 / 9;
    max-height: 220px;
    border: 1px dashed var(--line2);
    border-radius: var(--radius-sm);
    background: linear-gradient(180deg, rgba(16, 22, 34, 0.92), rgba(10, 14, 22, 0.96));
    margin-bottom: 8px;
    overflow: hidden;
    user-select: none;
  }
  .hud-canvas-tag {
    position: absolute;
    right: 6px;
    bottom: 4px;
    font-size: 10px;
    color: var(--muted);
    pointer-events: none;
  }
  .hud-box {
    position: absolute;
    padding: 3px 7px;
    border-radius: 4px;
    border: 1px solid rgba(255, 255, 255, 0.25);
    font-size: 11px;
    cursor: grab;
    touch-action: none;
    white-space: nowrap;
  }
  .hud-box.dragging {
    cursor: grabbing;
    border-color: var(--accent);
  }
  .hud-col-inp {
    width: 28px;
    height: 22px;
    padding: 0;
    border: 1px solid var(--line);
    border-radius: 4px;
    background: transparent;
  }
</style>
