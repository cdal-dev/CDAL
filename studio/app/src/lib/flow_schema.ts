// Schema types and validation for CDAL Studio's Trigger -> Condition -> Action + MCM Visual Flow Builder.
// Uses strictly erasable TypeScript syntax so Node.js and Vite can run it identically.

export type HudMetric = "hp" | "stamina" | "mp" | "coords" | "time" | "fps" | "target" | "zone";
export type WeatherPresetKey =
  | "clear"
  | "partly_cloudy"
  | "overcast"
  | "dense_fog"
  | "light_rain"
  | "storm"
  | "snow"
  | "blizzard";

export interface HudElement {
  id: string;
  label: string;
  metric: HudMetric;
  x_pct: number;
  y_pct: number;
  color?: string;
  scale?: number;
  bg?: boolean;
}

export type McmControl =
  | {
      id: string;
      kind: "checkbox";
      label: string;
      default_bool: boolean;
    }
  | {
      id: string;
      kind: "slider";
      label: string;
      default_num: number;
      min: number;
      max: number;
      step: number;
    }
  | {
      id: string;
      kind: "button";
      label: string;
    }
  | {
      id: string;
      kind: "hotkey";
      label: string;
      default_hotkey: string;
    }
  | {
      id: string;
      kind: "live_readout";
      label: string;
      metric: HudMetric;
    };

export type FlowTrigger =
  | { kind: "on_world_ready" }
  | { kind: "on_frame_interval"; interval_ms: number }
  | { kind: "on_hotkey"; hotkey: string }
  | { kind: "on_button"; control_id: string }
  | { kind: "on_mcm_hotkey"; control_id: string }
  | { kind: "on_battle_start" }
  | { kind: "on_battle_end" }
  | { kind: "on_equip_change" }
  | { kind: "on_save_load" }
  | { kind: "on_fishing_result" }
  | { kind: "on_loot_pickup" }
  | { kind: "on_skill_learned" }
  | { kind: "on_pet_summoned" }
  | { kind: "on_quest_dialogue" }
  | { kind: "on_journal_unlocked" }
  | { kind: "on_minigame_record" }
  | { kind: "on_boss_rush_event" }
  | { kind: "weapon_draw"; state?: "any" | "drawn" | "sheathed" }
  | { kind: "on_mount_changed" }
  | { kind: "on_grab_changed" }
  | { kind: "on_attack_hit" }
  | { kind: "on_kill" }
  | { kind: "on_just_action" }
  | { kind: "on_groggy_changed" }
  | { kind: "on_buff_applied" }
  | { kind: "on_buff_removed" }
  | { kind: "on_interaction_request" | "on_interaction_received" | "on_interaction_result"; interaction_name?: string }
  | {
      kind: "on_hook";
      channel: string;
      target?: "dealt" | "taken";
      mult: number;
      mult_mcm_id?: string;
      add: number;
      priority: number;
    };

export type FlowCondition =
  | { kind: "in_battle"; expected: boolean }
  | { kind: "weapon_out"; expected: boolean }
  | { kind: "in_cc_state"; expected: boolean }
  | { kind: "weight_level_gte"; level: number }
  | { kind: "in_town"; expected: boolean }
  | { kind: "in_safe_zone"; expected: boolean }
  | { kind: "world_map_open"; expected: boolean }
  | { kind: "main_menu_open"; expected: boolean }
  | { kind: "menu_open"; expected: boolean }
  | { kind: "time_between"; start_hour: number; end_hour: number }
  | { kind: "mcm_bool"; control_id: string; expected: boolean }
  | { kind: "nearby_actors_gte"; radius: number; count: number }
  | { kind: "buff_active"; buff_row: number; expected: boolean }
  | { kind: "quest_completed"; quest_id: number; expected: boolean }
  | { kind: "sublevel_gte"; key: number; level: number }
  | { kind: "faction_agreement"; faction_a: number; faction_b: number; expected: number };

export type FlowAction =
  | { kind: "set_gameplay"; key: string; value: number | boolean; mcm_slider_id?: string }
  | { kind: "revert_gameplay"; key: string }
  | { kind: "set_item_tweak"; row: number; max_stack?: number; max_durability?: number; cooldown_ms?: number }
  | { kind: "set_store_tweak"; row: number; sell_percents?: number; buyable_stock_count?: number; is_blocked?: boolean }
  | { kind: "set_buff_tweak"; row: number; min_level?: number; max_level?: number; use_global_timer?: boolean }
  | { kind: "set_craft_tool_tweak"; row: number; is_blocked?: boolean; fail_item_row?: number }
  | { kind: "set_recipe_tweak"; row: number; craft_tool_row?: number; material_count_scale?: number; apply_enchant_level?: boolean }
  | {
      kind: "add_hook";
      channel: string;
      target?: "dealt" | "taken";
      mult: number;
      add: number;
      priority: number;
    }
  | { kind: "give_item"; row: number; count: number }
  | { kind: "teleport"; x: number; y: number; z: number; yaw_deg?: number; snap_ground?: boolean }
  | { kind: "set_time"; hour: number; minute: number }
  | { kind: "set_weather"; rain: number; snow: number; cloud: number; fog?: number; sun_brightness?: number; wetness?: number }
  | { kind: "show_toast"; title: string; message: string }
  | { kind: "log_message"; message: string }
  | { kind: "play_audio"; path: string; volume?: number }
  | { kind: "apply_appearance_preset"; part_key: number; mode: -1 | 0 | 1 }
  | { kind: "set_input_capture"; keyboard: boolean; mouse: boolean; camera: boolean }
  | { kind: "pet_summon"; mercenary_no: number }
  | { kind: "pet_dismiss"; mercenary_no: number }
  | { kind: "close_ui_panel"; panel_name: string }
  | { kind: "auto_pickup" }
  | {
      kind: "spawn_vfx";
      path: string;
      tag?: string;
      attach_player?: boolean;
      socket?: string;
      offset_x?: number;
      offset_y?: number;
      offset_z?: number;
      rx?: number;
      ry?: number;
      rz?: number;
      scale?: number;
      speed?: number;
      looping?: boolean;
      duration?: number;
    }
  | {
      kind: "vfx_playback";
      tag: string;
      op: "set_speed" | "pause" | "resume" | "restart" | "set_looping" | "stop";
      speed?: number;
      looping?: boolean;
    }
  | {
      kind: "spawn_beam_vfx";
      path: string;
      tag?: string;
      source_socket?: string;
      target_mode: "target_or_nearby" | "nearby";
      target_socket?: string;
      max_range?: number;
      scale?: number;
      duration?: number;
    }
  | {
      kind: "raycast_vfx";
      mode: "dir" | "segment";
      origin_mode: "player_aim" | "camera" | "custom";
      max_dist?: number;
      layer?: number;
      ox?: number;
      oy?: number;
      oz?: number;
      dx?: number;
      dy?: number;
      dz?: number;
      x2?: number;
      y2?: number;
      z2?: number;
      travel_effect?: string;
      impact_effect?: string;
      scale?: number;
      duration?: number;
    }
  | { kind: "combat_hitstop"; duration_ms: number; scale?: number }
  | { kind: "apply_buff"; buff_row: number; duration_ms?: number; skill_row?: number }
  | { kind: "remove_buff"; uid: number }
  | { kind: "clear_buffs" }
  | { kind: "combat_stat_bonus"; stat_id: number; delta: number }
  | { kind: "add_groggy"; amount: number }
  | { kind: "apply_impulse"; vx: number; vy: number; vz: number; scalar?: number }
  | { kind: "play_wwise_event"; event_name: string }
  | { kind: "set_resolution_scale"; scale: number }
  | { kind: "set_camera_rig"; distance_scale?: number; yaw_speed?: number; pitch_speed?: number; camera_shake?: boolean }
  | { kind: "set_gamepad_camera"; sensitivity_x?: number; sensitivity_y?: number; inner_deadzone?: number; curve?: number }
  | { kind: "set_hud_letterbox"; enabled: boolean; scale?: number }
  | { kind: "set_hud_element"; name: string; visible: boolean }
  | {
      kind: "set_blood";
      decal_lifetime_scale?: number;
      splatter_scale?: number;
      pool_scale?: number;
      pool_lifetime_scale?: number;
      max_body_decals?: number;
      droplet_count_scale?: number;
      spray_velocity_scale?: number;
      gravity_scale?: number;
      sim_speed_scale?: number;
      opacity_scale?: number;
      decal_all_surfaces?: boolean;
      wetness_duration_scale?: number;
    }
  | {
      kind: "set_destruction";
      persistent?: boolean;
      lifetime_scale?: number;
      max_pieces?: number;
      fragility?: number;
      easy_shatter?: boolean;
      world_gravity_scale?: number;
    }
  | { kind: "set_npc_collision"; enabled: boolean }
  | {
      kind: "set_ragdoll_tuning";
      impulse_scale?: number;
      instant_free_fall?: boolean;
      motor_stiffness?: number;
      never_freeze?: boolean;
      unclamp_speed?: boolean;
      death_launch_scale?: number;
      gravity_factor?: number;
      linear_damping?: number;
      angular_damping?: number;
      corpse_lifetime_sec?: number;
      max_dead_bodies?: number;
    }
  | {
      kind: "trigger_ragdoll";
      preset?: "dynamic" | "die" | "pulse" | "spring" | "keyframed" | "freezing" | "off" | number;
      preset_id?: number;
      actor_key?: number;
      duration_sec?: number;
    }
  | { kind: "full_heal" }
  | { kind: "reset_weather" }
  | { kind: "weather_preset"; preset: WeatherPresetKey }
  | { kind: "toggle_godmode"; enabled: boolean }
  | { kind: "auto_eat_check"; item_row: number; threshold_pct: number; cooldown_sec?: number };

export interface FlowRule {
  id: string;
  name: string;
  enabled: boolean;
  trigger: FlowTrigger;
  conditions: FlowCondition[];
  actions: FlowAction[];
}

export interface FlowDocument {
  version: 1;
  mod_name: string;
  mcm_title?: string;
  mcm_controls: McmControl[];
  hud_suppress_menus?: boolean;
  hud_elements?: HudElement[];
  rules: FlowRule[];
}

export const HOOK_CHANNEL_LIST = [
  "on_damage",
  "on_stamina_cost",
  "on_mp_cost",
  "on_shop_price",
  "on_craft_cost",
  "on_gather_mult",
  "on_parry_window",
  "on_move_speed",
  "on_jump_scale",
  "on_skill_xp",
  "on_durability_wear",
  "on_item_cooldown",
  "on_loot_drop",
  "on_catch_quantity",
  "on_trap_chance",
  "on_parry_range",
  "on_wind",
  "on_conquest_gauge",
  "on_boss_rush_limit",
  "on_camera_distance",
  "on_camera_turn_speed",
  "on_gamepad_sensitivity",
  "on_blood_decal_lifetime",
  "on_blood_splatter_scale",
  "on_destruction_lifetime",
] as const;

export const RAGDOLL_PRESET_OPTIONS = [
  { value: "dynamic", label: "dynamic (1)" },
  { value: "die", label: "die (4)" },
  { value: "pulse", label: "pulse (2)" },
  { value: "spring", label: "spring (3)" },
  { value: "keyframed", label: "keyframed (0)" },
  { value: "freezing", label: "freezing (5)" },
  { value: "off", label: "off (6)" },
] as const;

export const GAMEPLAY_KEYS_META: { key: string; label: string; kind: "number" | "bool"; def: number | boolean }[] = [
  { key: "move_speed", label: "Move Speed Scale", kind: "number", def: 1.25 },
  { key: "jump_scale", label: "Jump Height Scale", kind: "number", def: 1.2 },
  { key: "stamina_cost_scale", label: "Stamina Cost Scale", kind: "number", def: 0.5 },
  { key: "mp_cost_scale", label: "MP Cost Scale", kind: "number", def: 0.5 },
  { key: "damage_dealt", label: "Damage Dealt Scale", kind: "number", def: 1.5 },
  { key: "damage_taken", label: "Damage Taken Scale", kind: "number", def: 0.5 },
  { key: "parry_window_scale", label: "Parry Window Scale", kind: "number", def: 1.5 },
  { key: "parry_range_scale", label: "Parry Range Scale", kind: "number", def: 1.25 },
  { key: "gather_multiplier", label: "Gathering Multiplier", kind: "number", def: 2 },
  { key: "fish_catch_multiplier", label: "Fish Catch Multiplier", kind: "number", def: 3 },
  { key: "bug_catch_multiplier", label: "Bug Catch Multiplier", kind: "number", def: 3 },
  { key: "trap_chance_scale", label: "Trap Chance Scale", kind: "number", def: 1.5 },
  { key: "skill_xp_multiplier", label: "Skill XP Multiplier", kind: "number", def: 2.0 },
  { key: "durability_wear", label: "Durability Wear Scale", kind: "number", def: 0.25 },
  { key: "shop_price_scale", label: "Shop Price Scale", kind: "number", def: 0.5 },
  { key: "craft_cost_scale", label: "Craft Cost Scale", kind: "number", def: 0.5 },
  { key: "item_cooldown_scale", label: "Item Cooldown Scale", kind: "number", def: 0.5 },
  { key: "loot_drop_scale", label: "Loot Drop Rate Scale", kind: "number", def: 2.0 },
  { key: "wind_scale", label: "Wind Intensity Scale", kind: "number", def: 1.5 },
  { key: "conquest_gauge_scale", label: "Conquest Gauge Scale", kind: "number", def: 1.5 },
  { key: "boss_rush_limit_scale", label: "Boss Rush Limit Scale", kind: "number", def: 2.0 },
  { key: "ammo_saving", label: "Ammo Saving", kind: "bool", def: true },
  { key: "stealth", label: "Stealth Mode", kind: "bool", def: true },
  { key: "no_wanted", label: "No Wanted Bounties", kind: "bool", def: true },
  { key: "ignore_wanted_surcharge", label: "Ignore Wanted Surcharge", kind: "bool", def: true },
  { key: "flight_freedom", label: "Flight Freedom", kind: "bool", def: true },
  { key: "dragon_anywhere", label: "Dragon Anywhere", kind: "bool", def: true },
  { key: "mount_display_stamina_lock", label: "Mount Stamina Lock", kind: "bool", def: true },
  { key: "trails_enabled", label: "Movement Trails", kind: "bool", def: true },
  { key: "pet_loose_loot_blocked", label: "Block Pet Loose Loot", kind: "bool", def: true },
  { key: "pet_body_loot_blocked", label: "Block Pet Body Loot", kind: "bool", def: true },
  { key: "minigame_ban_bypass", label: "Minigame Ban Bypass", kind: "bool", def: true },
  { key: "attack_speed_scale", label: "Attack Speed Scale", kind: "number", def: 1.2 },
  { key: "move_speed_stat_scale", label: "Movement Speed Stat Scale", kind: "number", def: 1.15 },
  { key: "action_speed_scale", label: "Action Animation Speed", kind: "number", def: 1.2 },
  { key: "knockback_scale", label: "Knockback Impulse Scale", kind: "number", def: 1.5 },
  { key: "life_steal", label: "Life Steal Ratio", kind: "number", def: 0.1 },
  { key: "groggy_scale", label: "Groggy / Stagger Scale", kind: "number", def: 1.5 },
  { key: "hp_regen_scale", label: "HP Regen Scale", kind: "number", def: 1.5 },
  { key: "stamina_regen_scale", label: "Stamina Regen Scale", kind: "number", def: 1.5 },
  { key: "mp_regen_scale", label: "MP Regen Scale", kind: "number", def: 1.5 },
  { key: "no_fall_damage", label: "No Fall Damage", kind: "bool", def: true },
  { key: "day_speed", label: "Day-Night Cycle Speed", kind: "number", def: 1.0 },
  { key: "fast_travel_anywhere", label: "Fast Travel Anywhere", kind: "bool", def: true },
  { key: "resolution_scale", label: "Render Resolution Scale", kind: "number", def: 1.0 },
];

export const HUD_METRIC_OPTIONS: { value: HudMetric; label: string }[] = [
  { value: "hp", label: "Player HP" },
  { value: "stamina", label: "Stamina" },
  { value: "mp", label: "MP / Resource" },
  { value: "fps", label: "FPS" },
  { value: "coords", label: "XYZ Coords" },
  { value: "time", label: "Game Time" },
  { value: "target", label: "Locked Target" },
  { value: "zone", label: "Town / Safe Zone" },
];

export const WEATHER_PRESET_OPTIONS: { value: WeatherPresetKey; label: string }[] = [
  { value: "clear", label: "Clear" },
  { value: "partly_cloudy", label: "Partly Cloudy" },
  { value: "overcast", label: "Overcast" },
  { value: "dense_fog", label: "Dense Fog" },
  { value: "light_rain", label: "Light Rain" },
  { value: "storm", label: "Storm" },
  { value: "snow", label: "Snow" },
  { value: "blizzard", label: "Blizzard" },
];

export function sanitizeIdent(raw: string, fallback = "item"): string {
  const cleaned = raw
    .trim()
    .toLowerCase()
    .replace(/[^a-z0-9_]+/g, "_")
    .replace(/^_+/, "")
    .replace(/_+$/, "");
  if (!cleaned) return fallback;
  return /^[0-9]/.test(cleaned) ? `k_${cleaned}` : cleaned;
}

export function defaultFlowDocument(modName = "Visual Flow Mod"): FlowDocument {
  return {
    version: 1,
    mod_name: modName,
    mcm_title: modName,
    mcm_controls: [
      {
        id: "enabled",
        kind: "checkbox",
        label: "Enable mod rules",
        default_bool: true,
      },
    ],
    rules: [
      {
        id: "rule_1",
        name: "Welcome speed boost in town",
        enabled: true,
        trigger: { kind: "on_hook", channel: "on_move_speed", mult: 1.35, add: 0, priority: 0 },
        conditions: [
          { kind: "mcm_bool", control_id: "enabled", expected: true },
          { kind: "in_town", expected: true },
        ],
        actions: [],
      },
    ],
  };
}

export function parseFlowDocument(rawJson: string): { doc: FlowDocument | null; error: string } {
  try {
    const raw = JSON.parse(rawJson);
    if (!raw || typeof raw !== "object" || Array.isArray(raw)) {
      return { doc: null, error: "flow.json must be a JSON object" };
    }
    if (raw.version !== 1) {
      return { doc: null, error: "flow.json version must be 1" };
    }
    const mod_name = typeof raw.mod_name === "string" && raw.mod_name.trim() ? raw.mod_name.trim() : "Visual Flow Mod";
    const mcm_title = typeof raw.mcm_title === "string" && raw.mcm_title.trim() ? raw.mcm_title.trim() : mod_name;
    const mcm_controls: McmControl[] = Array.isArray(raw.mcm_controls)
      ? raw.mcm_controls.filter(
          (c: any) =>
            c &&
            typeof c === "object" &&
            typeof c.id === "string" &&
            (c.kind === "checkbox" ||
              c.kind === "slider" ||
              c.kind === "button" ||
              c.kind === "hotkey" ||
              c.kind === "live_readout"),
        )
      : [];
    const VALID_METRICS = new Set(["hp", "stamina", "mp", "coords", "time", "fps", "target", "zone"]);
    const hud_elements: HudElement[] = Array.isArray(raw.hud_elements)
      ? raw.hud_elements
          .filter((h: any) => h && typeof h === "object" && VALID_METRICS.has(h.metric))
          .map((h: any, i: number) => ({
            id: typeof h.id === "string" && h.id.trim() ? h.id.trim() : `hud_${i + 1}`,
            label: typeof h.label === "string" ? h.label : String(h.metric).toUpperCase(),
            metric: h.metric as HudMetric,
            x_pct: Number.isFinite(Number(h.x_pct)) ? Math.max(2, Math.min(96, Number(h.x_pct))) : 4,
            y_pct: Number.isFinite(Number(h.y_pct)) ? Math.max(2, Math.min(96, Number(h.y_pct))) : 4 + i * 6,
            color: typeof h.color === "string" && h.color.trim() ? h.color.trim() : "#F8FAFCFF",
            scale: Number.isFinite(Number(h.scale)) ? Math.max(0.6, Math.min(2.5, Number(h.scale))) : 1.0,
            bg: h.bg !== false,
          }))
      : [];
    const hud_suppress_menus = raw.hud_suppress_menus !== false;
    if (!Array.isArray(raw.rules)) {
      return { doc: null, error: "flow.json must have a rules array" };
    }
    const rules: FlowRule[] = raw.rules
      .filter(
        (r: any) => r && typeof r === "object" && r.trigger && typeof r.trigger.kind === "string" && Array.isArray(r.conditions) && Array.isArray(r.actions),
      )
      .map((r: any) => ({
        ...r,
        actions: r.actions.map((a: any) =>
          a && (a.kind === "set_gameplay" || a.kind === "revert_gameplay") && a.key === "gather_mult"
            ? { ...a, key: "gather_multiplier" }
            : a,
        ),
      }));
    return {
      doc: { version: 1, mod_name, mcm_title, mcm_controls, hud_suppress_menus, hud_elements, rules },
      error: "",
    };
  } catch (e) {
    return { doc: null, error: String(e) };
  }
}
