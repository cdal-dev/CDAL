<script lang="ts">
  import Icon from "./Icon.svelte";
  import { api, type TableRowHit } from "./api";
  import { formatJson } from "./highlight";
  import { t } from "./i18n.svelte";

  interface Props {
    text: string;
    onchange: (next: string) => void;
    onSave?: () => void;
    onLivePreview?: ((jsonText: string) => Promise<void> | void) | null;
    onRevertPreview?: (() => Promise<void> | void) | null;
    liveConnected?: boolean;
  }

  let {
    text,
    onchange,
    onSave,
    onLivePreview = null,
    onRevertPreview = null,
    liveConnected = false,
  }: Props = $props();

  interface GameplayMeta {
    key: string;
    label: string;
    group: "Combat" | "Economy & Resources" | "Progression & Movement" | "World & Companions" | "Quality of Life";
    kind: "float" | "int" | "bool";
    min: number;
    max: number;
    step: number;
    def: number | boolean;
    unit?: string;
  }

  const GAMEPLAY_FIELDS: GameplayMeta[] = [
    { key: "damage_dealt", label: "Damage Dealt", group: "Combat", kind: "float", min: 0.0, max: 20.0, step: 0.05, def: 1.0, unit: "x" },
    { key: "damage_taken", label: "Damage Taken", group: "Combat", kind: "float", min: 0.0, max: 5.0, step: 0.05, def: 1.0, unit: "x" },
    { key: "attack_speed_scale", label: "Attack Speed Scale", group: "Combat", kind: "float", min: 0.25, max: 3.0, step: 0.05, def: 1.0, unit: "x" },
    { key: "action_speed_scale", label: "Action Animation Speed", group: "Combat", kind: "float", min: 0.1, max: 3.0, step: 0.05, def: 1.0, unit: "x" },
    { key: "move_speed_stat_scale", label: "Combat Move Speed Scale", group: "Combat", kind: "float", min: 0.25, max: 3.0, step: 0.05, def: 1.0, unit: "x" },
    { key: "knockback_scale", label: "Knockback Impulse Scale", group: "Combat", kind: "float", min: 0.0, max: 5.0, step: 0.05, def: 1.0, unit: "x" },
    { key: "life_steal", label: "Life Steal Ratio", group: "Combat", kind: "float", min: 0.0, max: 1.0, step: 0.01, def: 0.0 },
    { key: "groggy_scale", label: "Groggy / Stagger Scale", group: "Combat", kind: "float", min: 0.0, max: 10.0, step: 0.05, def: 1.0, unit: "x" },
    { key: "parry_window_scale", label: "Parry Window Scale", group: "Combat", kind: "float", min: 0.5, max: 5.0, step: 0.05, def: 1.0, unit: "x" },
    { key: "parry_range_scale", label: "Parry Range Scale", group: "Combat", kind: "float", min: 0.25, max: 5.0, step: 0.05, def: 1.0, unit: "x" },
    { key: "conquest_gauge_scale", label: "Conquest Gauge Scale", group: "Combat", kind: "float", min: 0.0, max: 5.0, step: 0.05, def: 1.0, unit: "x" },
    { key: "boss_rush_limit_scale", label: "Boss Rush Limit Scale", group: "Combat", kind: "float", min: 0.25, max: 10.0, step: 0.05, def: 1.0, unit: "x" },
    { key: "hp_regen_scale", label: "HP Regen Scale", group: "Economy & Resources", kind: "float", min: 0.0, max: 10.0, step: 0.05, def: 1.0, unit: "x" },
    { key: "stamina_regen_scale", label: "Stamina Regen Scale", group: "Economy & Resources", kind: "float", min: 0.0, max: 10.0, step: 0.05, def: 1.0, unit: "x" },
    { key: "mp_regen_scale", label: "MP Regen Scale", group: "Economy & Resources", kind: "float", min: 0.0, max: 10.0, step: 0.05, def: 1.0, unit: "x" },
    { key: "stamina_cost_scale", label: "Stamina Cost Scale", group: "Economy & Resources", kind: "float", min: 0.0, max: 5.0, step: 0.05, def: 1.0, unit: "x" },
    { key: "mp_cost_scale", label: "MP Cost Scale", group: "Economy & Resources", kind: "float", min: 0.0, max: 5.0, step: 0.05, def: 1.0, unit: "x" },
    { key: "gather_multiplier", label: "Gather Multiplier", group: "Economy & Resources", kind: "int", min: 1, max: 10, step: 1, def: 1, unit: "x" },
    { key: "fish_catch_multiplier", label: "Fish Catch Multiplier", group: "Economy & Resources", kind: "int", min: 1, max: 100, step: 1, def: 1, unit: "x" },
    { key: "bug_catch_multiplier", label: "Bug Catch Multiplier", group: "Economy & Resources", kind: "int", min: 1, max: 100, step: 1, def: 1, unit: "x" },
    { key: "trap_chance_scale", label: "Trap Chance Scale", group: "Economy & Resources", kind: "float", min: 0.0, max: 10.0, step: 0.1, def: 1.0, unit: "x" },
    { key: "craft_cost_scale", label: "Craft Cost Scale", group: "Economy & Resources", kind: "float", min: 0.0, max: 1.0, step: 0.05, def: 1.0, unit: "x" },
    { key: "shop_price_scale", label: "Shop Price Scale", group: "Economy & Resources", kind: "float", min: 0.0, max: 5.0, step: 0.05, def: 1.0, unit: "x" },
    { key: "item_cooldown_scale", label: "Item Cooldown Scale", group: "Economy & Resources", kind: "float", min: 0.0, max: 10.0, step: 0.05, def: 1.0, unit: "x" },
    { key: "loot_drop_scale", label: "Loot Drop Rate Scale", group: "Economy & Resources", kind: "float", min: 0.0, max: 20.0, step: 0.1, def: 1.0, unit: "x" },
    { key: "skill_xp_multiplier", label: "Skill XP Multiplier", group: "Progression & Movement", kind: "float", min: 0.0, max: 100.0, step: 0.1, def: 1.0, unit: "x" },
    { key: "durability_wear", label: "Durability Wear Scale", group: "Progression & Movement", kind: "float", min: 0.0, max: 1.0, step: 0.05, def: 1.0, unit: "x" },
    { key: "interact_hold", label: "Interact Hold Seconds", group: "Progression & Movement", kind: "float", min: 0.0, max: 5.0, step: 0.05, def: 0.0, unit: "s" },
    { key: "move_speed", label: "Move Speed Scale", group: "Progression & Movement", kind: "float", min: 0.1, max: 10.0, step: 0.05, def: 1.0, unit: "x" },
    { key: "jump_scale", label: "Jump Scale", group: "Progression & Movement", kind: "float", min: 0.1, max: 5.0, step: 0.05, def: 1.0, unit: "x" },
    { key: "fly_speed", label: "Free-Fly Speed", group: "Progression & Movement", kind: "float", min: 5.0, max: 200.0, step: 1.0, def: 25.0 },
    { key: "wind_scale", label: "Wind Intensity Scale", group: "World & Companions", kind: "float", min: 0.0, max: 5.0, step: 0.05, def: 1.0, unit: "x" },
    { key: "day_speed", label: "Day-Night Cycle Speed", group: "World & Companions", kind: "float", min: 0.0, max: 20.0, step: 0.1, def: 1.0, unit: "x" },
    { key: "fast_travel_anywhere", label: "Fast Travel Anywhere", group: "World & Companions", kind: "bool", min: 0, max: 1, step: 1, def: false },
    { key: "trails_enabled", label: "Movement Trails", group: "World & Companions", kind: "bool", min: 0, max: 1, step: 1, def: true },
    { key: "dragon_anywhere", label: "Dragon Anywhere", group: "World & Companions", kind: "bool", min: 0, max: 1, step: 1, def: false },
    { key: "mount_display_stamina_lock", label: "Mount Stamina Lock", group: "World & Companions", kind: "bool", min: 0, max: 1, step: 1, def: false },
    { key: "pet_loose_loot_blocked", label: "Block Pet Loose Loot", group: "World & Companions", kind: "bool", min: 0, max: 1, step: 1, def: false },
    { key: "pet_body_loot_blocked", label: "Block Pet Body Loot", group: "World & Companions", kind: "bool", min: 0, max: 1, step: 1, def: false },
    { key: "minigame_ban_bypass", label: "Minigame Ban Bypass", group: "World & Companions", kind: "bool", min: 0, max: 1, step: 1, def: false },
    { key: "no_fall_damage", label: "No Fall Damage", group: "Quality of Life", kind: "bool", min: 0, max: 1, step: 1, def: false },
    { key: "resolution_scale", label: "Render Resolution Scale", group: "Quality of Life", kind: "float", min: 0.25, max: 2.0, step: 0.05, def: 1.0, unit: "x" },
    { key: "menu_time_scale", label: "Menu Time Scale", group: "Quality of Life", kind: "float", min: 0.0, max: 1.0, step: 0.05, def: 0.3, unit: "x" },
    { key: "game_speed", label: "World Game Speed", group: "Quality of Life", kind: "float", min: 0.05, max: 5.0, step: 0.05, def: 1.0, unit: "x" },
    { key: "infinite_items", label: "Infinite Items Mode (0-2)", group: "Quality of Life", kind: "int", min: 0, max: 2, step: 1, def: 0 },
    { key: "ammo_saving", label: "Ammo Saving", group: "Quality of Life", kind: "bool", min: 0, max: 1, step: 1, def: false },
    { key: "flight_freedom", label: "Flight Freedom", group: "Quality of Life", kind: "bool", min: 0, max: 1, step: 1, def: false },
    { key: "no_timewrap_cooldown", label: "No Time-Wrap Cooldown", group: "Quality of Life", kind: "bool", min: 0, max: 1, step: 1, def: false },
    { key: "stealth", label: "Stealth Mode", group: "Quality of Life", kind: "bool", min: 0, max: 1, step: 1, def: false },
    { key: "no_wanted", label: "No Wanted Level", group: "Quality of Life", kind: "bool", min: 0, max: 1, step: 1, def: false },
    { key: "ignore_wanted_surcharge", label: "Ignore Wanted Surcharge", group: "Quality of Life", kind: "bool", min: 0, max: 1, step: 1, def: false },
  ];

  const HOOK_CHANNELS = [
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
  ];

  interface V6FieldMeta {
    section: "camera" | "gamepad" | "hud" | "blood" | "physics";
    key: string;
    label: string;
    kind: "float" | "int" | "bool";
    min: number;
    max: number;
    step: number;
    def: number | boolean;
  }

  const V6_SECTION_FIELDS: V6FieldMeta[] = [
    { section: "camera", key: "distance_scale", label: "Distance Scale", kind: "float", min: 0.25, max: 4.0, step: 0.05, def: 1.0 },
    { section: "camera", key: "offset_x", label: "Offset X", kind: "float", min: -3.0, max: 3.0, step: 0.05, def: 0.0 },
    { section: "camera", key: "offset_y", label: "Offset Y", kind: "float", min: -3.0, max: 3.0, step: 0.05, def: 0.0 },
    { section: "camera", key: "offset_z", label: "Offset Z", kind: "float", min: -5.0, max: 5.0, step: 0.05, def: 0.0 },
    { section: "camera", key: "yaw_speed", label: "Yaw Speed", kind: "float", min: 0.1, max: 5.0, step: 0.05, def: 1.0 },
    { section: "camera", key: "pitch_speed", label: "Pitch Speed", kind: "float", min: 0.1, max: 5.0, step: 0.05, def: 1.0 },
    { section: "camera", key: "input_damping", label: "Input Damping", kind: "float", min: 0.0, max: 1.0, step: 0.02, def: 0.2 },
    { section: "camera", key: "pivot_smoothing", label: "Pivot Smoothing", kind: "float", min: 0.0, max: 100.0, step: 0.5, def: 12.0 },
    { section: "camera", key: "sway_scale", label: "Sway Scale", kind: "float", min: 0.0, max: 3.0, step: 0.05, def: 1.0 },
    { section: "camera", key: "pitch_zoom", label: "Pitch Zoom", kind: "bool", min: 0, max: 1, step: 1, def: true },
    { section: "camera", key: "camera_shake", label: "Camera Shake", kind: "bool", min: 0, max: 1, step: 1, def: true },
    { section: "camera", key: "fov", label: "FOV Override", kind: "float", min: 30.0, max: 140.0, step: 1.0, def: 75.0 },
    { section: "gamepad", key: "sensitivity_x", label: "Right Stick X Sensitivity", kind: "float", min: 0.1, max: 5.0, step: 0.05, def: 1.0 },
    { section: "gamepad", key: "sensitivity_y", label: "Right Stick Y Sensitivity", kind: "float", min: 0.1, max: 5.0, step: 0.05, def: 1.0 },
    { section: "gamepad", key: "inner_deadzone", label: "Inner Deadzone", kind: "float", min: 0.0, max: 0.6, step: 0.01, def: 0.08 },
    { section: "gamepad", key: "outer_deadzone", label: "Outer Deadzone", kind: "float", min: 0.0, max: 0.5, step: 0.01, def: 0.0 },
    { section: "gamepad", key: "curve", label: "Response Curve", kind: "float", min: 0.25, max: 4.0, step: 0.05, def: 1.0 },
    { section: "hud", key: "letterbox", label: "Letterbox Enabled", kind: "bool", min: 0, max: 1, step: 1, def: true },
    { section: "hud", key: "letterbox_scale", label: "Letterbox Scale", kind: "float", min: 0.0, max: 4.0, step: 0.05, def: 1.0 },
    { section: "blood", key: "decal_lifetime_scale", label: "Decal Lifetime Scale", kind: "float", min: 0.05, max: 100.0, step: 0.1, def: 1.0 },
    { section: "blood", key: "decal_fade_scale", label: "Decal Fade Scale", kind: "float", min: 0.05, max: 20.0, step: 0.05, def: 1.0 },
    { section: "blood", key: "splatter_scale", label: "Splatter Scale", kind: "float", min: 0.05, max: 10.0, step: 0.05, def: 1.0 },
    { section: "blood", key: "splatter_lifetime_scale", label: "Splatter Lifetime Scale", kind: "float", min: 0.05, max: 100.0, step: 0.1, def: 1.0 },
    { section: "blood", key: "pool_scale", label: "Pool Scale", kind: "float", min: 0.05, max: 10.0, step: 0.05, def: 1.0 },
    { section: "blood", key: "pool_lifetime_scale", label: "Pool Lifetime Scale", kind: "float", min: 0.1, max: 30.0, step: 0.1, def: 1.0 },
    { section: "blood", key: "max_body_decals", label: "Max Body Decals", kind: "int", min: 6, max: 32, step: 1, def: 6 },
    { section: "blood", key: "droplet_count_scale", label: "Droplet Count Scale", kind: "float", min: 0.05, max: 20.0, step: 0.1, def: 1.0 },
    { section: "blood", key: "spray_velocity_scale", label: "Spray Velocity Scale", kind: "float", min: 0.0, max: 20.0, step: 0.1, def: 1.0 },
    { section: "blood", key: "gravity_scale", label: "Blood Gravity Scale", kind: "float", min: -5.0, max: 10.0, step: 0.1, def: 1.0 },
    { section: "blood", key: "sim_speed_scale", label: "Blood Sim Speed Scale", kind: "float", min: 0.05, max: 10.0, step: 0.05, def: 1.0 },
    { section: "blood", key: "opacity_scale", label: "Blood Opacity Scale", kind: "float", min: 0.0, max: 10.0, step: 0.05, def: 1.0 },
    { section: "blood", key: "decal_all_surfaces", label: "Decals On All Surfaces", kind: "bool", min: 0, max: 1, step: 1, def: false },
    { section: "blood", key: "wetness_duration_scale", label: "Body Wetness Duration Scale", kind: "float", min: 0.05, max: 100.0, step: 0.25, def: 1.0 },
    { section: "blood", key: "player_only", label: "Player Blood Only", kind: "bool", min: 0, max: 1, step: 1, def: false },
    { section: "blood", key: "npc_only", label: "NPC Blood Only", kind: "bool", min: 0, max: 1, step: 1, def: false },
    { section: "physics", key: "destruction_persistent", label: "Persistent Destruction", kind: "bool", min: 0, max: 1, step: 1, def: false },
    { section: "physics", key: "destruction_full_physics_debris", label: "Full Physics Debris (No Stand-Ins)", kind: "bool", min: 0, max: 1, step: 1, def: false },
    { section: "physics", key: "destruction_lifetime_scale", label: "Destruction Lifetime Scale", kind: "float", min: 0.05, max: 100.0, step: 0.1, def: 1.0 },
    { section: "physics", key: "destruction_max_pieces", label: "Max Debris Pieces", kind: "int", min: 100, max: 10000000, step: 1000, def: 100000 },
    { section: "physics", key: "debris_fade_scale", label: "Debris Fade Scale", kind: "float", min: 0.05, max: 100.0, step: 0.1, def: 1.0 },
    { section: "physics", key: "destruction_distance_scale", label: "Destruction Distance Scale", kind: "float", min: 0.1, max: 20.0, step: 0.1, def: 1.0 },
    { section: "physics", key: "destruction_fragility", label: "Destruction Fragility Boost", kind: "int", min: 0, max: 10, step: 1, def: 0 },
    { section: "physics", key: "destruction_easy_shatter", label: "Easy Shatter Breakables", kind: "bool", min: 0, max: 1, step: 1, def: false },
    { section: "physics", key: "world_gravity_scale", label: "World Gravity Scale", kind: "float", min: 0.0, max: 5.0, step: 0.05, def: 1.0 },
    { section: "physics", key: "npc_collision", label: "NPC Collision", kind: "bool", min: 0, max: 1, step: 1, def: true },
    { section: "physics", key: "ragdoll_impulse_scale", label: "Ragdoll Hit Impulse Scale", kind: "float", min: 0.0, max: 10.0, step: 0.1, def: 1.0 },
    { section: "physics", key: "ragdoll_horizontal_scale", label: "Ragdoll Horizontal Knockback", kind: "float", min: 0.0, max: 10.0, step: 0.1, def: 1.0 },
    { section: "physics", key: "ragdoll_upward_lift", label: "Ragdoll Upward Lift", kind: "float", min: -20.0, max: 25.0, step: 0.25, def: 0.0 },
    { section: "physics", key: "ragdoll_velocity_scale", label: "Ragdoll Momentum Scale", kind: "float", min: 0.0, max: 5.0, step: 0.1, def: 1.0 },
    { section: "physics", key: "ragdoll_transition_scale", label: "Ragdoll Transition Scale", kind: "float", min: 0.1, max: 5.0, step: 0.1, def: 1.0 },
    { section: "physics", key: "ragdoll_instant_free_fall", label: "Ragdoll Instant Free-Fall", kind: "bool", min: 0, max: 1, step: 1, def: false },
    { section: "physics", key: "ragdoll_motor_stiffness", label: "Ragdoll Motor Stiffness", kind: "float", min: 0.0, max: 1.0, step: 0.05, def: 1.0 },
    { section: "physics", key: "ragdoll_never_freeze", label: "Never-Freeze Ragdolls", kind: "bool", min: 0, max: 1, step: 1, def: false },
    { section: "physics", key: "ragdoll_unclamp_speed", label: "Unclamp Ragdoll Max Speed", kind: "bool", min: 0, max: 1, step: 1, def: false },
    { section: "physics", key: "ragdoll_death_launch_scale", label: "Ragdoll Death Launch Scale", kind: "float", min: 0.0, max: 50.0, step: 0.1, def: 1.0 },
    { section: "physics", key: "ragdoll_gravity_factor", label: "Ragdoll Gravity Factor", kind: "float", min: -5.0, max: 10.0, step: 0.05, def: 1.0 },
    { section: "physics", key: "ragdoll_linear_damping", label: "Ragdoll Linear Damping (-1 Native)", kind: "float", min: -1.0, max: 50.0, step: 0.1, def: -1.0 },
    { section: "physics", key: "ragdoll_angular_damping", label: "Ragdoll Angular Damping (-1 Native)", kind: "float", min: -1.0, max: 50.0, step: 0.1, def: -1.0 },
    { section: "physics", key: "corpse_lifetime_sec", label: "Corpse Persistence (s)", kind: "float", min: 1.0, max: 3600.0, step: 5.0, def: 10.0 },
    { section: "physics", key: "max_dead_bodies", label: "Max Dead Bodies", kind: "int", min: 5, max: 500, step: 5, def: 30 },
  ];

  let newRowId = $state("");
  let newRowName = $state("");
  let newRowStack = $state("999");
  let newRowDur = $state("");
  let newRowCooldown = $state("");
  let newTableRowId = $state("");
  let newTableRowName = $state("");
  let pickQuery = $state("");
  let pickBusy = $state(false);
  let pickHits = $state<TableRowHit[]>([]);
  let pickErr = $state("");
  let previewBusy = $state(false);
  let activeOnly = $state(false);
  let activeSection = $state<"gameplay" | "camera" | "hud" | "blood_physics" | "items" | "stores" | "buffs" | "craft_tools" | "recipes" | "hooks">("gameplay");

  const parsed = $derived.by<{ obj: Record<string, any> | null; err: string }>(() => {
    try {
      const v = text.trim() ? JSON.parse(text) : { schema_version: 2, items: {}, gameplay: {}, hooks: [] };
      if (!v || typeof v !== "object" || Array.isArray(v)) {
        return { obj: null, err: "tweaks.json must be a JSON object" };
      }
      return { obj: v as Record<string, any>, err: "" };
    } catch (e) {
      return { obj: null, err: String(e) };
    }
  });

  const API9_V6_CHANNELS = new Set([
    "on_camera_distance", "on_camera_turn_speed", "on_gamepad_sensitivity",
    "on_blood_decal_lifetime", "on_blood_splatter_scale",
    "on_destruction_lifetime",
  ]);
  const API9_V6_GAMEPLAY_KEYS = new Set([
    "camera_distance_scale", "camera_offset_x", "camera_offset_y", "camera_offset_z",
    "camera_yaw_speed", "camera_pitch_speed", "camera_input_damping", "camera_pivot_smoothing",
    "camera_sway_scale", "camera_pitch_zoom", "camera_shake",
    "gamepad_sensitivity_x", "gamepad_sensitivity_y", "gamepad_inner_deadzone",
    "gamepad_outer_deadzone", "gamepad_curve", "hud_letterbox", "hud_letterbox_scale",
    "blood_decal_lifetime_scale", "blood_decal_fade_scale", "blood_splatter_scale",
    "blood_splatter_lifetime_scale", "blood_pool_scale", "blood_pool_lifetime_scale",
    "blood_max_body_decals", "blood_player_only", "blood_npc_only",
    "blood_droplet_count_scale", "blood_spray_velocity_scale", "blood_gravity_scale",
    "blood_sim_speed_scale", "blood_opacity_scale", "blood_decal_all_surfaces",
    "blood_wetness_duration_scale",
    "physics_destruction_lifetime_scale", "physics_destruction_distance_scale",
    "physics_destruction_max_pieces", "physics_debris_fade_scale",
    "physics_destruction_persistent", "physics_destruction_full_physics",
    "physics_destruction_fragility", "physics_destruction_easy_shatter",
    "physics_world_gravity_scale", "physics_npc_collision",
    "physics_ragdoll_impulse_scale", "physics_ragdoll_horizontal_scale",
    "physics_ragdoll_upward_lift", "physics_ragdoll_velocity_scale",
    "physics_ragdoll_transition_scale", "physics_ragdoll_instant_free_fall",
    "physics_ragdoll_motor_stiffness", "physics_ragdoll_never_freeze",
    "physics_ragdoll_unclamp_speed", "physics_ragdoll_death_launch_scale",
    "physics_ragdoll_gravity_factor", "physics_ragdoll_linear_damping",
    "physics_ragdoll_angular_damping", "physics_corpse_lifetime_sec",
    "physics_max_dead_bodies",
  ]);
  const API8_V5_KEYS = new Set([
    "attack_speed_scale", "move_speed_stat_scale", "action_speed_scale", "knockback_scale",
    "life_steal", "groggy_scale", "hp_regen_scale", "stamina_regen_scale", "mp_regen_scale",
    "no_fall_damage", "day_speed", "fast_travel_anywhere", "resolution_scale",
  ]);
  const API7_V4_KEYS = new Set([
    "parry_range_scale", "wind_scale", "conquest_gauge_scale", "trap_chance_scale",
    "boss_rush_limit_scale", "ignore_wanted_surcharge", "trails_enabled",
    "pet_loose_loot_blocked", "pet_body_loot_blocked", "minigame_ban_bypass",
    "dragon_anywhere", "mount_display_stamina_lock", "fish_catch_multiplier", "bug_catch_multiplier",
  ]);
  const API7_V4_CHANNELS = new Set([
    "on_catch_quantity", "on_trap_chance", "on_parry_range",
    "on_wind", "on_conquest_gauge", "on_boss_rush_limit",
  ]);

  function needsSchemaV6(o: Record<string, any>): boolean {
    for (const sec of ["camera", "gamepad", "hud", "blood", "physics"]) {
      const m = o[sec];
      if (m && typeof m === "object" && Object.keys(m).some((k) => k !== "note")) return true;
    }
    if (o.gameplay && Object.keys(o.gameplay).some((k) => API9_V6_GAMEPLAY_KEYS.has(k))) return true;
    if (Array.isArray(o.hooks) && o.hooks.some((h: any) => API9_V6_CHANNELS.has(h?.channel))) return true;
    return false;
  }

  function needsSchemaV5(o: Record<string, any>): boolean {
    return Boolean(o.gameplay && Object.keys(o.gameplay).some((k) => API8_V5_KEYS.has(k)));
  }

  function needsSchemaV4(o: Record<string, any>): boolean {
    if (o.recipes && Object.keys(o.recipes).length > 0) return true;
    if (o.gameplay && Object.keys(o.gameplay).some((k) => API7_V4_KEYS.has(k))) return true;
    if (Array.isArray(o.hooks) && o.hooks.some((h: any) => API7_V4_CHANNELS.has(h?.channel))) return true;
    return false;
  }

  function needsSchemaV3(o: Record<string, any>): boolean {
    if (o.stores && Object.keys(o.stores).length > 0) return true;
    if (o.buffs && Object.keys(o.buffs).length > 0) return true;
    if (o.craft_tools && Object.keys(o.craft_tools).length > 0) return true;
    if (o.items && typeof o.items === "object") {
      for (const v of Object.values(o.items) as any[]) {
        if (v && v.cooldown_ms !== undefined) return true;
      }
    }
    if (o.gameplay && (o.gameplay.item_cooldown_scale !== undefined || o.gameplay.loot_drop_scale !== undefined)) return true;
    if (Array.isArray(o.hooks) && o.hooks.some((h: any) => h?.channel === "on_item_cooldown" || h?.channel === "on_loot_drop")) return true;
    return false;
  }

  function commit(mut: (obj: Record<string, any>) => void) {
    const base: Record<string, any> = parsed.obj
      ? JSON.parse(JSON.stringify(parsed.obj))
      : { schema_version: 2, items: {}, gameplay: {}, hooks: [] };
    if (base.schema_version === undefined) base.schema_version = 2;
    mut(base);
    if (needsSchemaV6(base)) base.schema_version = 6;
    else if (needsSchemaV5(base)) base.schema_version = Math.max(Number(base.schema_version) || 2, 5);
    else if (needsSchemaV4(base)) base.schema_version = Math.max(Number(base.schema_version) || 2, 4);
    else if (needsSchemaV3(base)) base.schema_version = Math.max(Number(base.schema_version) || 2, 3);
    onchange(formatJson(JSON.stringify(base)));
  }

  function setV6Field(meta: V6FieldMeta, enabled: boolean, rawVal?: number | boolean) {
    commit((o) => {
      if (!o[meta.section] || typeof o[meta.section] !== "object" || Array.isArray(o[meta.section])) {
        o[meta.section] = {};
      }
      if (!enabled) {
        delete o[meta.section][meta.key];
        if (Object.keys(o[meta.section]).length === 0) delete o[meta.section];
      } else {
        const val = rawVal !== undefined ? rawVal : meta.def;
        o[meta.section][meta.key] = meta.kind === "int" && typeof val === "number" ? Math.round(val) : val;
      }
    });
  }

  function setHudElementsList(field: "hide_elements" | "show_elements", csv: string) {
    const names = csv.split(",").map((s) => s.trim()).filter(Boolean);
    commit((o) => {
      if (!o.hud || typeof o.hud !== "object" || Array.isArray(o.hud)) o.hud = {};
      if (names.length === 0) {
        delete o.hud[field];
        if (Object.keys(o.hud).length === 0) delete o.hud;
      } else {
        o.hud[field] = names;
      }
    });
  }

  function setGameplayKey(meta: GameplayMeta, enabled: boolean, rawVal?: number | boolean) {
    commit((o) => {
      if (!o.gameplay || typeof o.gameplay !== "object" || Array.isArray(o.gameplay)) o.gameplay = {};
      if (!enabled) {
        delete o.gameplay[meta.key];
      } else {
        const val = rawVal !== undefined ? rawVal : meta.def;
        o.gameplay[meta.key] = meta.kind === "int" && typeof val === "number" ? Math.round(val) : val;
      }
    });
  }

  function upsertItem(rowKey: string, name: string, maxStackStr: string, maxDurStr: string, cooldownStr = "") {
    const rowNum = Number(rowKey.trim());
    if (!Number.isInteger(rowNum) || rowNum < 0 || rowNum > 65535) return;
    commit((o) => {
      if (!o.items || typeof o.items !== "object" || Array.isArray(o.items)) o.items = {};
      const entry: Record<string, any> = {};
      if (name.trim()) entry.name = name.trim();
      if (maxStackStr.trim() !== "") {
        const ms = Math.max(1, Math.min(1_000_000_000, Math.round(Number(maxStackStr))));
        if (Number.isFinite(ms)) entry.max_stack = ms;
      }
      if (maxDurStr.trim() !== "") {
        const md = Math.max(0, Math.min(65535, Math.round(Number(maxDurStr))));
        if (Number.isFinite(md)) entry.max_durability = md;
      }
      if (cooldownStr.trim() !== "") {
        const cd = Math.max(0, Math.min(3_600_000, Math.round(Number(cooldownStr))));
        if (Number.isFinite(cd)) entry.cooldown_ms = cd;
      }
      if (entry.max_stack !== undefined || entry.max_durability !== undefined || entry.cooldown_ms !== undefined) {
        o.items[String(rowNum)] = entry;
      }
    });
  }

  function removeItem(rowKey: string) {
    commit((o) => {
      if (o.items && typeof o.items === "object") delete o.items[rowKey];
    });
  }

  function upsertTableRow(section: "stores" | "buffs" | "craft_tools" | "recipes", rowKey: string, patch: Record<string, any>) {
    const rowNum = Number(rowKey.trim());
    if (!Number.isInteger(rowNum) || rowNum < 0 || rowNum > 65535) return;
    commit((o) => {
      if (!o[section] || typeof o[section] !== "object" || Array.isArray(o[section])) o[section] = {};
      const cur = (o[section][String(rowNum)] && typeof o[section][String(rowNum)] === "object")
        ? { ...o[section][String(rowNum)] }
        : {};
      const next = { ...cur, ...patch };
      for (const k of Object.keys(next)) {
        if (next[k] === undefined || next[k] === "") delete next[k];
      }
      o[section][String(rowNum)] = next;
    });
  }

  function removeTableRow(section: "stores" | "buffs" | "craft_tools" | "recipes", rowKey: string) {
    commit((o) => {
      if (o[section] && typeof o[section] === "object") delete o[section][rowKey];
    });
  }

  async function searchLiveTable(tbl: "items" | "stores" | "buffs" | "craft_tools" | "recipes") {
    if (!liveConnected || pickBusy) return;
    pickBusy = true;
    pickErr = "";
    try {
      const res = await api.devBridgeTableSearch(tbl, pickQuery, 15);
      if (!res.connected || !res.ok) {
        pickErr = res.error ?? t("Table search failed");
        pickHits = [];
      } else {
        pickHits = res.rows;
      }
    } catch (e) {
      pickErr = String(e);
    } finally {
      pickBusy = false;
    }
  }

  function addHook() {
    commit((o) => {
      if (!Array.isArray(o.hooks)) o.hooks = [];
      if (o.hooks.length >= 32) return;
      o.hooks.push({ channel: "on_stamina_cost", mult: 0.75, add: 0, priority: 0, enabled: true });
    });
  }

  function updateHook(idx: number, patch: Record<string, any>) {
    commit((o) => {
      if (!Array.isArray(o.hooks) || !o.hooks[idx]) return;
      const next = { ...o.hooks[idx], ...patch };
      if (next.channel === "on_damage" && !next.target) next.target = "dealt";
      if (next.channel !== "on_damage") delete next.target;
      o.hooks[idx] = next;
    });
  }

  function removeHook(idx: number) {
    commit((o) => {
      if (Array.isArray(o.hooks)) o.hooks.splice(idx, 1);
    });
  }

  async function handlePreview() {
    if (!onLivePreview || parsed.err) return;
    previewBusy = true;
    try {
      await onLivePreview(text);
    } finally {
      previewBusy = false;
    }
  }

  async function handleRevertPreview() {
    if (!onRevertPreview) return;
    previewBusy = true;
    try {
      await onRevertPreview();
    } finally {
      previewBusy = false;
    }
  }

  const itemRows = $derived.by(() => {
    const items = parsed.obj?.items;
    if (!items || typeof items !== "object" || Array.isArray(items)) return [];
    return Object.entries(items).map(([row, v]: [string, any]) => ({
      row,
      name: typeof v?.name === "string" ? v.name : "",
      max_stack: v?.max_stack !== undefined ? String(v.max_stack) : "",
      max_durability: v?.max_durability !== undefined ? String(v.max_durability) : "",
      cooldown_ms: v?.cooldown_ms !== undefined ? String(v.cooldown_ms) : "",
    }));
  });

  function mapEntries(sec: string): [string, Record<string, any>][] {
    const m = parsed.obj?.[sec];
    if (!m || typeof m !== "object" || Array.isArray(m)) return [];
    return Object.entries(m).map(([k, v]) => [k, (v && typeof v === "object" ? v : {}) as Record<string, any>]);
  }
  const storeRows = $derived.by(() => mapEntries("stores"));
  const buffRows = $derived.by(() => mapEntries("buffs"));
  const craftToolRows = $derived.by(() => mapEntries("craft_tools"));
  const recipeRows = $derived.by(() => mapEntries("recipes"));

  const hooksList = $derived.by(() => {
    return Array.isArray(parsed.obj?.hooks) ? (parsed.obj!.hooks as Record<string, any>[]) : [];
  });

  const activeGameplayCount = $derived.by(() => {
    const gp = parsed.obj?.gameplay;
    return gp && typeof gp === "object" && !Array.isArray(gp)
      ? Object.keys(gp).filter((k) => k !== "note").length
      : 0;
  });

  function sectionKeyCount(sec: string): number {
    const m = parsed.obj?.[sec];
    return m && typeof m === "object" && !Array.isArray(m)
      ? Object.keys(m).filter((k) => k !== "note").length
      : 0;
  }
  const activeCameraCount = $derived(sectionKeyCount("camera") + sectionKeyCount("gamepad"));
  const activeHudCount = $derived(sectionKeyCount("hud"));
  const activeBloodPhysicsCount = $derived(sectionKeyCount("blood") + sectionKeyCount("physics"));
</script>

<div class="tweak-editor">
  <div class="te-top row">
    <div class="row wrap">
      <button class="head-chip" class:on={activeSection === "gameplay"} onclick={() => (activeSection = "gameplay")}>
        {t("Gameplay")} ({activeGameplayCount})
      </button>
      <button class="head-chip" class:on={activeSection === "camera"} onclick={() => (activeSection = "camera")}>
        {t("Camera & Pad")} ({activeCameraCount})
      </button>
      <button class="head-chip" class:on={activeSection === "hud"} onclick={() => (activeSection = "hud")}>
        {t("HUD")} ({activeHudCount})
      </button>
      <button class="head-chip" class:on={activeSection === "blood_physics"} onclick={() => (activeSection = "blood_physics")}>
        {t("Blood & Physics")} ({activeBloodPhysicsCount})
      </button>
      <button class="head-chip" class:on={activeSection === "items"} onclick={() => { activeSection = "items"; pickHits = []; }}>
        {t("Items")} ({itemRows.length})
      </button>
      <button class="head-chip" class:on={activeSection === "stores"} onclick={() => { activeSection = "stores"; pickHits = []; }}>
        {t("Stores")} ({storeRows.length})
      </button>
      <button class="head-chip" class:on={activeSection === "buffs"} onclick={() => { activeSection = "buffs"; pickHits = []; }}>
        {t("Buffs")} ({buffRows.length})
      </button>
      <button class="head-chip" class:on={activeSection === "craft_tools"} onclick={() => { activeSection = "craft_tools"; pickHits = []; }}>
        {t("Craft Tools")} ({craftToolRows.length})
      </button>
      <button class="head-chip" class:on={activeSection === "recipes"} onclick={() => { activeSection = "recipes"; pickHits = []; }}>
        {t("Recipes")} ({recipeRows.length})
      </button>
      <button class="head-chip" class:on={activeSection === "hooks"} onclick={() => (activeSection = "hooks")}>
        {t("Composable Hooks")} ({hooksList.length})
      </button>
    </div>
    <div class="row te-actions">
      {#if activeSection === "gameplay"}
        <button
          class="head-chip"
          class:on={activeOnly}
          onclick={() => (activeOnly = !activeOnly)}
        >{t("Active only")} ({activeGameplayCount})</button>
      {/if}
      {#if onLivePreview}
        <button class="mini-btn" disabled={!liveConnected || previewBusy || !!parsed.err} onclick={handlePreview} title={t("Push current tweaks live into the running game without saving (use Revert to undo)")}>
          <Icon name="play" size={12} /> {t("Live Preview")}
        </button>
      {/if}
      {#if onRevertPreview}
        <button class="mini-btn" disabled={!liveConnected || previewBusy} onclick={handleRevertPreview}>
          {t("Revert")}
        </button>
      {/if}
      {#if onSave}
        <button class="primary mini-btn" onclick={() => onSave?.()}>{t("Save")}</button>
      {/if}
    </div>
  </div>

  {#if parsed.err}
    <div class="te-err">
      <span class="pill fail">{t("Invalid JSON")}</span>
      <span class="small muted">{parsed.err}</span>
    </div>
  {:else if parsed.obj}
    {@const gp = parsed.obj.gameplay ?? {}}

    {#if activeSection === "gameplay"}
      {#each ["Combat", "Economy & Resources", "Progression & Movement", "World & Companions", "Quality of Life"] as grp}
        {@const allInGroup = GAMEPLAY_FIELDS.filter((f) => f.group === grp)}
        {@const activeInGroup = allInGroup.filter((f) => gp[f.key] !== undefined).length}
        {@const visibleInGroup = activeOnly ? allInGroup.filter((f) => gp[f.key] !== undefined) : allInGroup}
        {#if visibleInGroup.length}
          <div class="te-group">
            <div class="te-group-head tiny muted">
              <span>{t(grp)}</span>
              <span class="faint mono">{activeInGroup}/{allInGroup.length}</span>
            </div>
            <div class="te-grid">
              {#each visibleInGroup as meta}
                {@const active = gp[meta.key] !== undefined}
                {@const curVal = active ? gp[meta.key] : meta.def}
                <div class="te-row" class:active>
                  {#if meta.kind === "bool"}
                    <span class="te-lbl-txt small" class:active-txt={active} title={t(meta.label)}>{t(meta.label)}</span>
                    <div class="te-ctrl">
                      <div class="seg te-seg">
                        <button class:on={!active} onclick={() => setGameplayKey(meta, false)}>{t("Default")}</button>
                        <button class:on={active && Boolean(curVal)} onclick={() => setGameplayKey(meta, true, true)}>{t("Enabled")}</button>
                        <button class:on={active && !Boolean(curVal)} onclick={() => setGameplayKey(meta, true, false)}>{t("Disabled")}</button>
                      </div>
                    </div>
                  {:else}
                    <label class="te-lbl small" class:active-txt={active} title={t(meta.label)}>
                      <input
                        type="checkbox"
                        checked={active}
                        onchange={(e) => setGameplayKey(meta, (e.currentTarget as HTMLInputElement).checked)}
                      />
                      <span>{t(meta.label)}</span>
                    </label>
                    <div class="te-ctrl">
                      <input
                        type="range"
                        class="te-range"
                        min={meta.min}
                        max={meta.max}
                        step={meta.step}
                        value={Number(curVal)}
                        oninput={(e) => setGameplayKey(meta, true, Number((e.currentTarget as HTMLInputElement).value))}
                      />
                      <input
                        type="number"
                        class="mono small te-num-compact"
                        min={meta.min}
                        max={meta.max}
                        step={meta.step}
                        value={Number(curVal)}
                        oninput={(e) => {
                          const n = Number((e.currentTarget as HTMLInputElement).value);
                          if (Number.isFinite(n)) setGameplayKey(meta, true, Math.max(meta.min, Math.min(meta.max, n)));
                        }}
                      />
                      <span class="tiny muted te-unit">{meta.unit ?? ""}</span>
                      <button
                        class="te-reset"
                        class:invisible={!active}
                        disabled={!active}
                        title={t("Reset")}
                        onclick={() => setGameplayKey(meta, false)}
                      ><Icon name="x" size={11} /></button>
                    </div>
                  {/if}
                </div>
              {/each}
            </div>
          </div>
        {/if}
      {/each}
      {#if activeOnly && activeGameplayCount === 0}
        <div class="muted small">{t("No active overrides.")}</div>
      {/if}
    {:else if activeSection === "camera" || activeSection === "hud" || activeSection === "blood_physics"}
      {@const secs = activeSection === "camera" ? (["camera", "gamepad"] as const) : activeSection === "hud" ? (["hud"] as const) : (["blood", "physics"] as const)}
      {#each secs as sec}
        {@const secObj = parsed.obj?.[sec] ?? {}}
        {@const secFields = V6_SECTION_FIELDS.filter((f) => f.section === sec)}
        {@const activeInSec = secFields.filter((f) => secObj[f.key] !== undefined).length}
        <div class="te-group">
          <div class="te-group-head tiny muted">
            <span>{sec}</span>
            <span class="faint mono">{activeInSec}/{secFields.length}</span>
          </div>
          <div class="te-grid">
            {#each secFields as meta}
              {@const active = secObj[meta.key] !== undefined}
              {@const curVal = active ? secObj[meta.key] : meta.def}
              <div class="te-row" class:active>
                {#if meta.kind === "bool"}
                  <span class="te-lbl-txt small" class:active-txt={active}>{t(meta.label)}</span>
                  <div class="te-ctrl">
                    <div class="seg te-seg">
                      <button class:on={!active} onclick={() => setV6Field(meta, false)}>{t("Default")}</button>
                      <button class:on={active && Boolean(curVal)} onclick={() => setV6Field(meta, true, true)}>{t("Enabled")}</button>
                      <button class:on={active && !Boolean(curVal)} onclick={() => setV6Field(meta, true, false)}>{t("Disabled")}</button>
                    </div>
                  </div>
                {:else}
                  <label class="te-lbl small" class:active-txt={active}>
                    <input
                      type="checkbox"
                      checked={active}
                      onchange={(e) => setV6Field(meta, (e.currentTarget as HTMLInputElement).checked)}
                    />
                    <span>{t(meta.label)}</span>
                  </label>
                  <div class="te-ctrl">
                    <input
                      type="range"
                      class="te-range"
                      min={meta.min}
                      max={meta.max}
                      step={meta.step}
                      value={Number(curVal)}
                      oninput={(e) => setV6Field(meta, true, Number((e.currentTarget as HTMLInputElement).value))}
                    />
                    <input
                      type="number"
                      class="mono small te-num-compact"
                      min={meta.min}
                      max={meta.max}
                      step={meta.step}
                      value={Number(curVal)}
                      oninput={(e) => {
                        const n = Number((e.currentTarget as HTMLInputElement).value);
                        if (Number.isFinite(n)) setV6Field(meta, true, Math.max(meta.min, Math.min(meta.max, n)));
                      }}
                    />
                    <button
                      class="te-reset"
                      class:invisible={!active}
                      disabled={!active}
                      title={t("Reset")}
                      onclick={() => setV6Field(meta, false)}
                    ><Icon name="x" size={11} /></button>
                  </div>
                {/if}
              </div>
            {/each}
          </div>
          {#if sec === "hud"}
            <div class="te-items-list" style="margin-top: 6px;">
              <div class="te-item-row">
                <span class="mono small te-row-badge">hide_elements</span>
                <input
                  class="small grow"
                  placeholder="CompassPanel, QuestTrackerPanel"
                  value={Array.isArray(secObj.hide_elements) ? secObj.hide_elements.join(", ") : ""}
                  onchange={(e) => setHudElementsList("hide_elements", (e.currentTarget as HTMLInputElement).value)}
                />
              </div>
              <div class="te-item-row">
                <span class="mono small te-row-badge">show_elements</span>
                <input
                  class="small grow"
                  placeholder="StatusGaugePanel"
                  value={Array.isArray(secObj.show_elements) ? secObj.show_elements.join(", ") : ""}
                  onchange={(e) => setHudElementsList("show_elements", (e.currentTarget as HTMLInputElement).value)}
                />
              </div>
            </div>
          {/if}
        </div>
      {/each}
    {:else if activeSection === "items"}
      <div class="te-group">
        <div class="te-group-head tiny muted">{t("ItemInfo definition overrides (auto-revert when mod disables)")}</div>
        <div class="te-items-list">
          {#each itemRows as row}
            <div class="te-item-row">
              <span class="mono small te-row-badge">#{row.row}</span>
              <input
                class="small"
                placeholder={t("Label (optional)")}
                value={row.name}
                onchange={(e) => upsertItem(row.row, (e.currentTarget as HTMLInputElement).value, row.max_stack, row.max_durability, row.cooldown_ms)}
              />
              <label class="row tiny muted">
                <span>max_stack</span>
                <input
                  type="number"
                  class="mono small te-num"
                  min={1}
                  max={1000000000}
                  value={row.max_stack}
                  onchange={(e) => upsertItem(row.row, row.name, (e.currentTarget as HTMLInputElement).value, row.max_durability, row.cooldown_ms)}
                />
              </label>
                <label class="row tiny muted">
                  <span>max_durability</span>
                  <input
                    type="number"
                    class="mono small te-num"
                    min={0}
                    max={65535}
                    value={row.max_durability}
                    onchange={(e) => upsertItem(row.row, row.name, row.max_stack, (e.currentTarget as HTMLInputElement).value, row.cooldown_ms)}
                  />
                </label>
                <label class="row tiny muted">
                  <span>cooldown_ms</span>
                  <input
                    type="number"
                    class="mono small te-num"
                    min={0}
                    max={3600000}
                    value={row.cooldown_ms}
                    onchange={(e) => upsertItem(row.row, row.name, row.max_stack, row.max_durability, (e.currentTarget as HTMLInputElement).value)}
                  />
                </label>
                <button class="icon-btn" title={t("Remove")} onclick={() => removeItem(row.row)}><Icon name="trash" size={13} /></button>
              </div>
            {/each}
          </div>
          <div class="row te-add-row">
            <input class="mono small te-num" type="number" min={0} max={65535} bind:value={newRowId} placeholder="Row ID" />
            <input class="small grow" bind:value={newRowName} placeholder={t("Item label (optional)")} />
            <input class="mono small te-num" type="number" min={1} bind:value={newRowStack} placeholder="max_stack" />
            <input class="mono small te-num" type="number" min={0} max={65535} bind:value={newRowDur} placeholder="max_dur" />
            <input class="mono small te-num" type="number" min={0} max={3600000} bind:value={newRowCooldown} placeholder="cooldown_ms" />
            <button
              onclick={() => {
                upsertItem(newRowId, newRowName, newRowStack, newRowDur, newRowCooldown);
                newRowId = "";
                newRowName = "";
                newRowCooldown = "";
              }}
            >{t("Add row")}</button>
          </div>
          {#if liveConnected}
            <div class="row te-add-row">
              <input class="small grow" bind:value={pickQuery} placeholder={t("Live search loaded items...")} onkeydown={(e) => e.key === "Enter" && void searchLiveTable("items")} />
              <button class="mini-btn" disabled={pickBusy} onclick={() => void searchLiveTable("items")}>{t("Pick Live")}</button>
            </div>
            {#if pickErr}<span class="tiny err">{pickErr}</span>{/if}
            {#if pickHits.length}
              <div class="row" style="gap: 4px; flex-wrap: wrap">
                {#each pickHits as h}
                  <button class="mini-btn" onclick={() => upsertItem(String(h.row), h.display_name || h.internal_name, String(h.max_stack ?? 999), String(h.max_durability ?? ""), String(h.cooldown_ms ?? ""))}>
                    + #{h.row} {h.display_name || h.internal_name}
                  </button>
                {/each}
              </div>
            {/if}
          {/if}
        </div>
    {:else if activeSection === "stores" || activeSection === "buffs" || activeSection === "craft_tools" || activeSection === "recipes"}
      {@const tblSec = activeSection}
      {@const rows = tblSec === "stores" ? storeRows : tblSec === "buffs" ? buffRows : tblSec === "craft_tools" ? craftToolRows : recipeRows}
      <div class="te-group">
        <div class="te-group-head tiny muted">
          {#if tblSec === "recipes"}{t("RecipeInfo overrides (auto-revert on unload/reload)")}{:else}{t("Schema v5 table overrides (auto-revert on unload/reload)")}{/if}
        </div>
        <div class="te-items-list">
          {#each rows as [rKey, rVal]}
            <div class="te-item-row">
              <span class="mono small te-row-badge">#{rKey}</span>
              <input class="small" placeholder={t("Label (optional)")} value={String(rVal.name ?? "")} onchange={(e) => upsertTableRow(tblSec, rKey, { name: (e.currentTarget as HTMLInputElement).value })} />
              {#if tblSec === "stores"}
                <label class="row tiny muted"><span>sell_percents</span>
                  <input type="number" class="mono small te-num" min={0} max={10000} value={rVal.sell_percents ?? ""} onchange={(e) => upsertTableRow("stores", rKey, { sell_percents: (e.currentTarget as HTMLInputElement).value === "" ? undefined : Number((e.currentTarget as HTMLInputElement).value) })} />
                </label>
                <label class="row tiny muted"><span>buyable_stock</span>
                  <input type="number" class="mono small te-num" min={-1} max={1000000} value={rVal.buyable_stock_count ?? ""} onchange={(e) => upsertTableRow("stores", rKey, { buyable_stock_count: (e.currentTarget as HTMLInputElement).value === "" ? undefined : Number((e.currentTarget as HTMLInputElement).value) })} />
                </label>
                <label class="row tiny muted">
                  <input type="checkbox" style="width: auto" checked={rVal.is_blocked === true} onchange={(e) => upsertTableRow("stores", rKey, { is_blocked: (e.currentTarget as HTMLInputElement).checked })} />
                  <span>is_blocked</span>
                </label>
              {:else if tblSec === "buffs"}
                <label class="row tiny muted"><span>min_level</span>
                  <input type="number" class="mono small te-num" min={0} max={1000} value={rVal.min_level ?? ""} onchange={(e) => upsertTableRow("buffs", rKey, { min_level: (e.currentTarget as HTMLInputElement).value === "" ? undefined : Number((e.currentTarget as HTMLInputElement).value) })} />
                </label>
                <label class="row tiny muted"><span>max_level</span>
                  <input type="number" class="mono small te-num" min={0} max={1000} value={rVal.max_level ?? ""} onchange={(e) => upsertTableRow("buffs", rKey, { max_level: (e.currentTarget as HTMLInputElement).value === "" ? undefined : Number((e.currentTarget as HTMLInputElement).value) })} />
                </label>
                <label class="row tiny muted">
                  <input type="checkbox" style="width: auto" checked={rVal.use_global_timer === true} onchange={(e) => upsertTableRow("buffs", rKey, { use_global_timer: (e.currentTarget as HTMLInputElement).checked })} />
                  <span>use_global_timer</span>
                </label>
              {:else if tblSec === "craft_tools"}
                <label class="row tiny muted">
                  <input type="checkbox" style="width: auto" checked={rVal.is_blocked === true} onchange={(e) => upsertTableRow("craft_tools", rKey, { is_blocked: (e.currentTarget as HTMLInputElement).checked })} />
                  <span>is_blocked</span>
                </label>
                <label class="row tiny muted"><span>fail_item_row</span>
                  <input type="number" class="mono small te-num" min={0} max={65535} value={rVal.fail_item_row ?? ""} onchange={(e) => upsertTableRow("craft_tools", rKey, { fail_item_row: (e.currentTarget as HTMLInputElement).value === "" ? undefined : Number((e.currentTarget as HTMLInputElement).value) })} />
                </label>
              {:else}
                <label class="row tiny muted"><span>craft_tool_row</span>
                  <input type="number" class="mono small te-num" min={0} max={65535} value={rVal.craft_tool_row ?? ""} onchange={(e) => upsertTableRow("recipes", rKey, { craft_tool_row: (e.currentTarget as HTMLInputElement).value === "" ? undefined : Number((e.currentTarget as HTMLInputElement).value) })} />
                </label>
                <label class="row tiny muted"><span>required_knowledge_row</span>
                  <input type="number" class="mono small te-num" min={0} max={65535} value={rVal.required_knowledge_row ?? ""} onchange={(e) => upsertTableRow("recipes", rKey, { required_knowledge_row: (e.currentTarget as HTMLInputElement).value === "" ? undefined : Number((e.currentTarget as HTMLInputElement).value) })} />
                </label>
                <label class="row tiny muted"><span>material_count_scale</span>
                  <input type="number" class="mono small te-num" min={0} max={10} step={0.05} value={rVal.material_count_scale ?? ""} onchange={(e) => upsertTableRow("recipes", rKey, { material_count_scale: (e.currentTarget as HTMLInputElement).value === "" ? undefined : Number((e.currentTarget as HTMLInputElement).value) })} />
                </label>
                <label class="row tiny muted">
                  <input type="checkbox" style="width: auto" checked={rVal.apply_enchant_level === true} onchange={(e) => upsertTableRow("recipes", rKey, { apply_enchant_level: (e.currentTarget as HTMLInputElement).checked })} />
                  <span>apply_enchant_level</span>
                </label>
              {/if}
              <button class="icon-btn" title={t("Remove")} onclick={() => removeTableRow(tblSec, rKey)}><Icon name="trash" size={13} /></button>
            </div>
          {/each}
        </div>
        <div class="row te-add-row">
          <input class="mono small te-num" type="number" min={0} max={65535} bind:value={newTableRowId} placeholder="Row ID" />
          <input class="small grow" bind:value={newTableRowName} placeholder={t("Label (optional)")} />
          <button onclick={() => {
            const def = tblSec === "stores" ? { sell_percents: 100 } : tblSec === "buffs" ? { max_level: 10 } : tblSec === "craft_tools" ? { is_blocked: false } : { material_count_scale: 0.5 };
            upsertTableRow(tblSec, newTableRowId, { ...def, ...(newTableRowName.trim() ? { name: newTableRowName.trim() } : {}) });
            newTableRowId = ""; newTableRowName = "";
          }}>{t("Add row")}</button>
        </div>
        {#if liveConnected}
          <div class="row te-add-row">
            <input class="small grow" bind:value={pickQuery} placeholder={t("Live search loaded table rows...")} onkeydown={(e) => e.key === "Enter" && void searchLiveTable(tblSec)} />
            <button class="mini-btn" disabled={pickBusy} onclick={() => void searchLiveTable(tblSec)}>{t("Pick Live")}</button>
          </div>
          {#if pickErr}<span class="tiny err">{pickErr}</span>{/if}
          {#if pickHits.length}
            <div class="row" style="gap: 4px; flex-wrap: wrap">
              {#each pickHits as h}
                <button class="mini-btn" onclick={() => {
                  const def = tblSec === "stores"
                    ? { name: h.internal_name, sell_percents: h.sell_percents ?? 100, buyable_stock_count: h.buyable_stock_count ?? 10, is_blocked: h.is_blocked ?? false }
                    : tblSec === "buffs"
                      ? { name: h.internal_name, min_level: h.min_level ?? 1, max_level: h.max_level ?? 5, use_global_timer: h.use_global_timer ?? false }
                      : tblSec === "craft_tools"
                        ? { name: h.internal_name, is_blocked: h.is_blocked ?? false, fail_item_row: h.fail_item_row ?? 0 }
                        : { name: h.internal_name, craft_tool_row: h.craft_tool_row ?? 0, required_knowledge_row: h.required_knowledge_row ?? 0, apply_enchant_level: h.apply_enchant_level ?? false, material_count_scale: 1.0 };
                  upsertTableRow(tblSec, String(h.row), def);
                }}>+ #{h.row} {h.internal_name || h.display_name}</button>
              {/each}
            </div>
          {/if}
        {/if}
      </div>
    {:else if activeSection === "hooks"}
      <div class="te-group">
        <div class="row te-hook-bar">
          <span class="tiny muted">{t("Stack multipliers safely across multiple mods (`acc = acc * mult + add`).")}</span>
          <button class="mini-btn" disabled={hooksList.length >= 32} onclick={addHook}>+ {t("Add Hook Rule")}</button>
        </div>
        <div class="te-items-list">
          {#each hooksList as h, idx}
            {@const previewEff = (1.0 * Number(h.mult ?? 1.0) + Number(h.add ?? 0.0)).toFixed(2)}
            <div class="te-hook-row">
              <input
                type="checkbox"
                checked={h.enabled !== false}
                onchange={(e) => updateHook(idx, { enabled: (e.currentTarget as HTMLInputElement).checked })}
              />
              <select
                class="mono small"
                value={String(h.channel ?? "on_damage")}
                onchange={(e) => updateHook(idx, { channel: (e.currentTarget as HTMLSelectElement).value })}
              >
                {#each HOOK_CHANNELS as ch}
                  <option value={ch}>{ch}</option>
                {/each}
              </select>
              {#if h.channel === "on_damage"}
                <select
                  class="mono small"
                  value={String(h.target ?? "dealt")}
                  onchange={(e) => updateHook(idx, { target: (e.currentTarget as HTMLSelectElement).value })}
                >
                  <option value="dealt">dealt</option>
                  <option value="taken">taken</option>
                </select>
              {/if}
              <label class="row tiny muted">
                <span>mult</span>
                <input
                  type="number"
                  class="mono small te-num-sm"
                  step={0.05}
                  min={0}
                  max={100}
                  value={Number(h.mult ?? 1)}
                  oninput={(e) => updateHook(idx, { mult: Number((e.currentTarget as HTMLInputElement).value) || 0 })}
                />
              </label>
              <label class="row tiny muted">
                <span>add</span>
                <input
                  type="number"
                  class="mono small te-num-sm"
                  step={0.05}
                  min={-1000}
                  max={1000}
                  value={Number(h.add ?? 0)}
                  oninput={(e) => updateHook(idx, { add: Number((e.currentTarget as HTMLInputElement).value) || 0 })}
                />
              </label>
              <label class="row tiny muted">
                <span>prio</span>
                <input
                  type="number"
                  class="mono small te-num-sm"
                  step={1}
                  min={-1000}
                  max={1000}
                  value={Number(h.priority ?? 0)}
                  oninput={(e) => updateHook(idx, { priority: Math.round(Number((e.currentTarget as HTMLInputElement).value) || 0) })}
                />
              </label>
              <span class="pill plain mono tiny">=&gt; {previewEff}x</span>
              <button class="icon-btn" title={t("Remove")} onclick={() => removeHook(idx)}><Icon name="trash" size={13} /></button>
            </div>
          {/each}
        </div>
      </div>
    {/if}
  {/if}
</div>

<style>
  .tweak-editor {
    display: flex;
    flex-direction: column;
    gap: 10px;
    padding: 10px 12px;
    width: 100%;
    overflow-y: auto;
  }
  .te-top {
    justify-content: space-between;
    padding-bottom: 7px;
    border-bottom: 1px solid var(--line);
    flex-wrap: wrap;
    gap: 6px;
  }
  .te-actions {
    gap: 6px;
    flex-wrap: wrap;
  }
  .head-chip {
    all: unset;
    cursor: pointer;
    font-size: 11px;
    padding: 2px 8px;
    border-radius: var(--radius-sm);
    border: 1px solid var(--line2);
    color: var(--muted);
    background: var(--bg);
    white-space: nowrap;
  }
  .head-chip:hover { color: var(--text); background: var(--surface); }
  .head-chip.on { background: var(--sel); color: var(--text); border-color: var(--accent); }
  .mini-btn { padding: 1px 8px; min-height: 22px; font-size: 11.5px; }
  .icon-btn { all: unset; cursor: pointer; padding: 3px; border-radius: var(--radius-sm); color: var(--muted); display: inline-grid; }
  .icon-btn:hover { background: var(--sel); color: var(--text); }
  .te-err {
    display: flex;
    align-items: center;
    gap: 8px;
  }
  .te-group {
    display: flex;
    flex-direction: column;
    gap: 5px;
  }
  .te-group-head {
    display: flex;
    align-items: center;
    gap: 6px;
    text-transform: uppercase;
    letter-spacing: 0.04em;
    font-weight: 600;
  }
  .te-grid {
    display: grid;
    grid-template-columns: repeat(auto-fill, minmax(min(360px, 100%), 1fr));
    gap: 5px;
  }
  .te-row {
    border: 1px solid var(--line);
    border-radius: 5px;
    padding: 4px 8px;
    min-height: 32px;
    background: var(--surface);
    display: flex;
    flex-wrap: wrap;
    align-items: center;
    justify-content: space-between;
    gap: 8px;
  }
  .te-row.active {
    border-color: var(--accent);
    background: var(--bg);
  }
  .te-lbl {
    display: flex;
    align-items: center;
    gap: 6px;
    min-width: 0;
    flex: 1 1 135px;
    color: var(--muted);
    cursor: pointer;
  }
  .te-lbl span,
  .te-lbl-txt {
    white-space: nowrap;
    overflow: hidden;
    text-overflow: ellipsis;
  }
  .te-lbl-txt {
    min-width: 0;
    flex: 1 1 135px;
    color: var(--muted);
  }
  .active-txt {
    color: var(--text);
    font-weight: 600;
  }
  .te-ctrl {
    display: flex;
    align-items: center;
    gap: 5px;
    flex: 0 1 auto;
    min-width: 0;
    max-width: 100%;
  }
  .te-range {
    width: clamp(68px, 8vw, 92px);
    min-width: 64px;
    flex: 0 1 92px;
  }
  .te-num-compact {
    width: 74px;
    min-width: 70px;
    min-height: 22px;
    padding: 1px 6px;
    font-size: 11.5px;
    text-align: right;
  }
  .te-unit {
    min-width: 10px;
    text-align: left;
  }
  .te-reset {
    all: unset;
    cursor: pointer;
    width: 18px;
    height: 18px;
    display: inline-grid;
    place-items: center;
    border-radius: var(--radius-sm);
    color: var(--muted);
  }
  .te-reset:hover { background: var(--sel); color: var(--text); }
  .te-reset.invisible { visibility: hidden; pointer-events: none; }
  .te-seg button {
    padding: 1px 7px;
    min-height: 21px;
    font-size: 11px;
    white-space: nowrap;
  }
  .te-num {
    width: 96px;
    min-width: 84px;
    min-height: 22px;
    padding: 1px 6px;
    text-align: right;
  }
  .te-num-sm {
    width: 76px;
    min-width: 70px;
    min-height: 22px;
    padding: 1px 6px;
    text-align: right;
  }
  .te-items-list {
    display: flex;
    flex-direction: column;
    gap: 5px;
  }
  .te-item-row,
  .te-hook-row {
    display: flex;
    align-items: center;
    gap: 8px;
    flex-wrap: wrap;
    border: 1px solid var(--line);
    border-radius: 6px;
    padding: 5px 8px;
    background: var(--surface);
  }
  .te-item-row > input.small {
    flex: 1 1 160px;
    width: auto;
    min-width: 120px;
  }
  .te-hook-row select {
    width: auto;
    max-width: 100%;
    min-height: 24px;
    padding: 2px 8px;
  }
  .te-row-badge {
    font-weight: 700;
    color: var(--accent);
    min-width: 54px;
  }
  .te-add-row,
  .te-hook-bar {
    gap: 8px;
    flex-wrap: wrap;
    justify-content: space-between;
  }
  .te-add-row > input.grow {
    min-width: 140px;
  }
</style>
