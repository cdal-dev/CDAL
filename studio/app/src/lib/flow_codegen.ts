// Deterministic compiler from FlowDocument (flow.json) to clean BSX Lua (API 5-9) (`main.lua`) + script.json caps.

import {
  sanitizeIdent,
  type FlowAction,
  type FlowCondition,
  type FlowDocument,
  type FlowRule,
  type HudMetric,
  type WeatherPresetKey,
} from "./flow_schema";

export interface CompiledFlowResult {
  lua: string;
  uses: string[];
  changes: boolean;
  lua_api: number;
  warnings: string[];
}

function luaQuote(s: string): string {
  let out = "'";
  for (let i = 0; i < s.length; i++) {
    const ch = s[i];
    const code = s.charCodeAt(i);
    if (ch === "\\") out += "\\\\";
    else if (ch === "'") out += "\\'";
    else if (ch === "\n") out += "\\n";
    else if (ch === "\r") out += "\\r";
    else if (ch === "\t") out += "\\t";
    else if (code < 0x20 || code === 0x7f) {
      out += "\\" + String(code).padStart(3, "0");
    } else {
      out += ch;
    }
  }
  return out + "'";
}

function addCap(set: Set<string>, cap: string) {
  set.add(cap);
}

function collectConditionDeps(c: FlowCondition, caps: Set<string>) {
  switch (c.kind) {
    case "in_battle":
    case "weapon_out":
    case "in_cc_state":
    case "weight_level_gte":
    case "in_town":
    case "in_safe_zone":
    case "world_map_open":
    case "main_menu_open":
    case "menu_open":
      addCap(caps, "player");
      addCap(caps, "snapshots");
      break;
    case "time_between":
      addCap(caps, "world");
      break;
    case "nearby_actors_gte":
      addCap(caps, "player");
      addCap(caps, "snapshots");
      addCap(caps, "positions");
      break;
    case "buff_active":
    case "quest_completed":
    case "sublevel_gte":
    case "faction_agreement":
      addCap(caps, "player");
      addCap(caps, "snapshots");
      break;
    case "mcm_bool":
      break;
  }
}

const API8_COMBAT_GAMEPLAY_KEYS = new Set([
  "attack_speed_scale",
  "move_speed_stat_scale",
  "action_speed_scale",
  "knockback_scale",
  "life_steal",
  "groggy_scale",
]);

function collectActionDeps(a: FlowAction, caps: Set<string>): boolean {
  switch (a.kind) {
    case "set_gameplay":
    case "revert_gameplay":
      if (API8_COMBAT_GAMEPLAY_KEYS.has(a.key)) addCap(caps, "combat");
      if (a.key === "day_speed" || a.key === "fast_travel_anywhere" || a.key === "resolution_scale") addCap(caps, "world");
      addCap(caps, "server_commands");
      return true;
    case "set_item_tweak":
    case "set_store_tweak":
    case "set_buff_tweak":
    case "set_craft_tool_tweak":
    case "set_recipe_tweak":
    case "add_hook":
    case "give_item":
    case "teleport":
    case "set_time":
    case "set_weather":
    case "apply_appearance_preset":
    case "set_input_capture":
    case "pet_summon":
    case "pet_dismiss":
    case "close_ui_panel":
    case "auto_pickup":
      addCap(caps, "server_commands");
      return true;
    case "combat_hitstop":
    case "apply_buff":
    case "remove_buff":
    case "clear_buffs":
    case "combat_stat_bonus":
    case "add_groggy":
    case "apply_impulse":
      addCap(caps, "combat");
      addCap(caps, "server_commands");
      return true;
    case "play_wwise_event":
    case "set_resolution_scale":
      addCap(caps, "world");
      addCap(caps, "server_commands");
      return true;
    case "set_camera_rig":
    case "set_gamepad_camera":
      addCap(caps, "camera");
      addCap(caps, "server_commands");
      return true;
    case "set_hud_letterbox":
    case "set_hud_element":
      addCap(caps, "hud");
      addCap(caps, "server_commands");
      return true;
    case "set_blood":
      addCap(caps, "blood");
      addCap(caps, "server_commands");
      return true;
    case "set_destruction":
    case "set_npc_collision":
    case "set_ragdoll_tuning":
    case "trigger_ragdoll":
      addCap(caps, "physics");
      addCap(caps, "server_commands");
      return true;
    case "full_heal":
      addCap(caps, "player");
      addCap(caps, "snapshots");
      addCap(caps, "server_commands");
      return true;
    case "reset_weather":
    case "weather_preset":
      addCap(caps, "world");
      addCap(caps, "server_commands");
      return true;
    case "toggle_godmode":
      addCap(caps, "player");
      addCap(caps, "snapshots");
      addCap(caps, "server_commands");
      return true;
    case "auto_eat_check":
      addCap(caps, "player");
      addCap(caps, "snapshots");
      addCap(caps, "inventory");
      addCap(caps, "server_commands");
      return true;
    case "show_toast":
    case "log_message":
    case "play_audio":
      return false;
    case "spawn_vfx": {
      const hasPath = Boolean((a.path || "").trim());
      if (hasPath) {
        addCap(caps, "world");
        if (a.attach_player !== false) addCap(caps, "player");
      }
      return hasPath;
    }
    case "vfx_playback":
      addCap(caps, "world");
      return true;
    case "spawn_beam_vfx": {
      const hasPath = Boolean((a.path || "").trim());
      if (hasPath) {
        addCap(caps, "player");
        addCap(caps, "snapshots");
        addCap(caps, "positions");
        addCap(caps, "world");
      }
      return hasPath;
    }
    case "raycast_vfx":
      addCap(caps, "snapshots");
      addCap(caps, "world");
      if (a.origin_mode !== "custom") {
        addCap(caps, "player");
        addCap(caps, "positions");
      }
      return Boolean((a.travel_effect || "").trim() || (a.impact_effect || "").trim());
    default:
      return false;
  }
}

function finiteNum(val: unknown, fallback = 0): number {
  const n = Number(val);
  return Number.isFinite(n) ? n : fallback;
}

function clampNum(v: number, min: number, max: number): number {
  if (!Number.isFinite(v)) return min;
  return Math.max(min, Math.min(max, v));
}

function actionUsesVfx(a: FlowAction): boolean {
  return (
    (a.kind === "spawn_vfx" && Boolean((a.path || "").trim())) ||
    a.kind === "vfx_playback" ||
    (a.kind === "spawn_beam_vfx" && Boolean((a.path || "").trim())) ||
    (a.kind === "raycast_vfx" && Boolean((a.travel_effect || "").trim() || (a.impact_effect || "").trim()))
  );
}

function renderConditionExpr(
  c: FlowCondition,
  needPs: { val: boolean },
  needTime: { val: boolean },
  needActors: { val: boolean },
  needUiState: { val: boolean },
  mcmIds: Set<string>,
  warnings: string[],
  ruleName: string,
): string {
  switch (c.kind) {
    case "in_battle":
      needPs.val = true;
      return c.expected ? "(ps and ps.in_battle == true)" : "(ps and ps.in_battle == false)";
    case "weapon_out":
      needPs.val = true;
      return c.expected ? "(ps and ps.weapon_out == true)" : "(ps and ps.weapon_out == false)";
    case "in_cc_state":
      needPs.val = true;
      return c.expected ? "(ps and ps.in_cc_state == true)" : "(ps and ps.in_cc_state == false)";
    case "weight_level_gte":
      needPs.val = true;
      return `(ps and (ps.weight_level or 0) >= ${Math.round(finiteNum(c.level, 0))})`;
    case "in_town":
      needPs.val = true;
      return c.expected ? "(ps and ps.in_town == true)" : "(ps and ps.in_town == false)";
    case "in_safe_zone":
      needPs.val = true;
      return c.expected ? "(ps and ps.in_safe_zone == true)" : "(ps and ps.in_safe_zone == false)";
    case "world_map_open":
      needUiState.val = true;
      return c.expected ? "(ui_st and ui_st.world_map_open == true)" : "(ui_st and ui_st.world_map_open == false)";
    case "main_menu_open":
      needUiState.val = true;
      return c.expected ? "(ui_st and ui_st.main_menu_open == true)" : "(ui_st and ui_st.main_menu_open == false)";
    case "menu_open":
      needUiState.val = true;
      return c.expected ? "(ui_st and ui_st.menu_open == true)" : "(ui_st and ui_st.menu_open == false)";
    case "time_between": {
      needTime.val = true;
      const s = Math.round(clampNum(finiteNum(c.start_hour, 0), 0, 23));
      const e = Math.round(clampNum(finiteNum(c.end_hour, 23), 0, 23));
      if (s <= e) {
        return `(gt and gt.hour >= ${s} and gt.hour <= ${e})`;
      }
      return `(gt and (gt.hour >= ${s} or gt.hour <= ${e}))`;
    }
    case "mcm_bool": {
      const id = sanitizeIdent(c.control_id);
      if (!mcmIds.has(id)) {
        warnings.push(`Rule '${ruleName}' references missing MCM checkbox '${c.control_id}'`);
        return c.expected ? "false" : "true";
      }
      return c.expected ? `(cfg[${luaQuote(id)}] == true)` : `(not cfg[${luaQuote(id)}])`;
    }
    case "nearby_actors_gte": {
      needActors.val = true;
      const radius = clampNum(finiteNum(c.radius, 15), 0.1, 1000);
      const count = Math.max(1, Math.round(finiteNum(c.count, 1)));
      return `(#(game.actors.nearby(${radius.toFixed(1)}, ${count}) or {}) >= ${count})`;
    }
    case "buff_active": {
      const targetRow = Math.max(0, Math.round(finiteNum(c.buff_row, 0)));
      const helperCall = `(function() local ok_b, bl = pcall(game.buffs.active); if not ok_b or type(bl) ~= 'table' then return false end; for _, b in ipairs(bl) do if b.buff_row == ${targetRow} or b.skill_row == ${targetRow} then return true end end; return false end)()`;
      return c.expected ? helperCall : `(not ${helperCall})`;
    }
    case "quest_completed": {
      const qid = Math.max(0, Math.round(finiteNum(c.quest_id, 0)));
      const expr = `(function() local ok_q, st = pcall(game.quests.status, ${qid}); return ok_q and type(st) == 'table' and st.completed == true end)()`;
      return c.expected ? expr : `(not ${expr})`;
    }
    case "sublevel_gte": {
      const key = Math.max(0, Math.round(finiteNum(c.key, 0)));
      const lvl = Math.round(finiteNum(c.level, 0));
      return `(function() local ok_s, sl = pcall(game.skills.sublevel, ${key}); return ok_s and type(sl) == 'table' and (sl.level or 0) >= ${lvl} end)()`;
    }
    case "faction_agreement": {
      const fa = Math.round(clampNum(finiteNum(c.faction_a, 0), 0, 65535));
      const fb = Math.round(clampNum(finiteNum(c.faction_b, 0), 0, 65535));
      const ex = Math.round(clampNum(finiteNum(c.expected, 0), 0, 5));
      return `(function() local ok_f, ag = pcall(game.factions.agreement, ${fa}, ${fb}); return ok_f and ag == ${ex} end)()`;
    }
    default: {
      const unknownKind = String((c as { kind?: unknown })?.kind ?? "unknown").replace(/[\r\n]+/g, " ");
      const safeRule = String(ruleName ?? "").replace(/[\r\n]+/g, " ");
      warnings.push(`Rule '${safeRule}' has unsupported condition kind '${unknownKind}'`);
      return "false";
    }
  }
}

function renderActionLines(
  a: FlowAction,
  indent: string,
  hookHandlesVar: string | null,
  mcmSliderIds: Set<string>,
  warnings: string[],
  ruleName: string,
): string[] {
  switch (a.kind) {
    case "set_gameplay": {
      const key = a.key === "gather_mult" ? "gather_multiplier" : a.key;
      let valStr: string;
      if (a.mcm_slider_id && typeof a.value !== "boolean") {
        const sid = sanitizeIdent(a.mcm_slider_id);
        if (mcmSliderIds.has(sid)) {
          valStr = `cfg[${luaQuote(sid)}]`;
        } else {
          warnings.push(`Rule '${ruleName}' references missing MCM slider '${a.mcm_slider_id}'`);
          valStr = finiteNum(a.value, 1).toString();
        }
      } else {
        valStr = typeof a.value === "boolean" ? (a.value ? "true" : "false") : finiteNum(a.value, 1).toString();
      }
      return [`${indent}game.tweaks.set_gameplay(${luaQuote(key)}, ${valStr})`];
    }
    case "revert_gameplay": {
      const key = a.key === "gather_mult" ? "gather_multiplier" : a.key;
      return [`${indent}game.tweaks.revert_gameplay(${luaQuote(key)})`];
    }
    case "set_item_tweak": {
      const fields: string[] = [];
      if (a.max_stack != null) fields.push(`max_stack = ${Math.max(1, Math.round(finiteNum(a.max_stack, 1)))}`);
      if (a.max_durability != null) fields.push(`max_durability = ${Math.max(0, Math.round(finiteNum(a.max_durability, 0)))}`);
      if (a.cooldown_ms != null) fields.push(`cooldown_ms = ${Math.round(clampNum(finiteNum(a.cooldown_ms, 0), 0, 3600000))}`);
      return [`${indent}game.tweaks.set_item(${Math.max(0, Math.round(finiteNum(a.row, 0)))}, { ${fields.join(", ")} })`];
    }
    case "set_store_tweak": {
      const fields: string[] = [];
      if (a.sell_percents != null) fields.push(`sell_percents = ${Math.round(clampNum(finiteNum(a.sell_percents, 100), 0, 10000))}`);
      if (a.buyable_stock_count != null) fields.push(`buyable_stock_count = ${Math.round(clampNum(finiteNum(a.buyable_stock_count, 0), -1, 1000000))}`);
      if (a.is_blocked != null) fields.push(`is_blocked = ${a.is_blocked ? "true" : "false"}`);
      if (fields.length === 0) fields.push("sell_percents = 100");
      return [`${indent}game.tweaks.set_store(${Math.round(clampNum(finiteNum(a.row, 0), 0, 65535))}, { ${fields.join(", ")} })`];
    }
    case "set_buff_tweak": {
      const fields: string[] = [];
      if (a.min_level != null) fields.push(`min_level = ${Math.round(clampNum(finiteNum(a.min_level, 1), 0, 1000))}`);
      if (a.max_level != null) fields.push(`max_level = ${Math.round(clampNum(finiteNum(a.max_level, 1), 0, 1000))}`);
      if (a.use_global_timer != null) fields.push(`use_global_timer = ${a.use_global_timer ? "true" : "false"}`);
      if (fields.length === 0) fields.push("min_level = 1");
      return [`${indent}game.tweaks.set_buff(${Math.round(clampNum(finiteNum(a.row, 0), 0, 65535))}, { ${fields.join(", ")} })`];
    }
    case "set_craft_tool_tweak": {
      const fields: string[] = [];
      if (a.is_blocked != null) fields.push(`is_blocked = ${a.is_blocked ? "true" : "false"}`);
      if (a.fail_item_row != null) fields.push(`fail_item_row = ${Math.round(clampNum(finiteNum(a.fail_item_row, 0), 0, 65535))}`);
      if (fields.length === 0) fields.push("is_blocked = false");
      return [`${indent}game.tweaks.set_craft_tool(${Math.round(clampNum(finiteNum(a.row, 0), 0, 65535))}, { ${fields.join(", ")} })`];
    }
    case "set_recipe_tweak": {
      const fields: string[] = [];
      if (a.craft_tool_row != null) fields.push(`craft_tool_row = ${Math.round(clampNum(finiteNum(a.craft_tool_row, 0), 0, 65535))}`);
      if (a.material_count_scale != null) fields.push(`material_count_scale = ${clampNum(finiteNum(a.material_count_scale, 0.5), 0, 10).toFixed(2)}`);
      if (a.apply_enchant_level != null) fields.push(`apply_enchant_level = ${a.apply_enchant_level ? "true" : "false"}`);
      if (fields.length === 0) fields.push("material_count_scale = 0.50");
      return [`${indent}game.tweaks.set_recipe(${Math.round(clampNum(finiteNum(a.row, 0), 0, 65535))}, { ${fields.join(", ")} })`];
    }
    case "add_hook": {
      const opts = [
        `mult = ${finiteNum(a.mult, 1).toFixed(3)}`,
        `add = ${finiteNum(a.add, 0).toFixed(3)}`,
        `priority = ${Math.round(finiteNum(a.priority, 0))}`,
      ];
      if (a.channel === "on_damage" && a.target) opts.unshift(`target = ${luaQuote(a.target)}`);
      const call = `add_hook(${luaQuote(a.channel)}, { ${opts.join(", ")} })`;
      if (hookHandlesVar) {
        return [`${indent}local _h = ${call}`, `${indent}if _h then ${hookHandlesVar}[#${hookHandlesVar} + 1] = _h end`];
      }
      return [`${indent}${call}`];
    }
    case "give_item":
      return [`${indent}game.inventory.add(${Math.max(0, Math.round(finiteNum(a.row, 0)))}, ${Math.max(1, Math.round(finiteNum(a.count, 1)))})`];
    case "teleport": {
      const yawArg = a.yaw_deg != null && Number.isFinite(Number(a.yaw_deg)) ? Number(a.yaw_deg).toFixed(1) : "nil";
      const snapArg = a.snap_ground ? "true" : "false";
      return [`${indent}game.world.teleport(${finiteNum(a.x, 0).toFixed(2)}, ${finiteNum(a.y, 0).toFixed(2)}, ${finiteNum(a.z, 0).toFixed(2)}, ${yawArg}, ${snapArg})`];
    }
    case "set_time":
      return [`${indent}game.world.set_time(${Math.round(clampNum(finiteNum(a.hour, 12), 0, 23))}, ${Math.round(clampNum(finiteNum(a.minute, 0), 0, 59))}, 0, true)`];
    case "set_weather": {
      const rain = clampNum(finiteNum(a.rain, 0), 0, 1);
      const snow = clampNum(finiteNum(a.snow, 0), 0, 1);
      const cloud = clampNum(finiteNum(a.cloud, 0.2), 0, 1);
      const precip = Math.max(rain, snow);
      const humidity = clampNum(Math.max(precip * 0.9, cloud * 0.75, 0.2), 0, 1);
      const cloudAlpha = cloud > 0.01 ? clampNum(cloud * 1.15, 0, 1) : 0;
      const fog = clampNum(finiteNum(a.fog, precip > 0.2 ? precip * 0.45 : cloud * 0.25), 0, 1);
      const sun = clampNum(finiteNum(a.sun_brightness, clampNum(1.0 - cloud * 0.55, 0.25, 1.0)), 0.1, 2.0);
      const wetness = clampNum(finiteNum(a.wetness, rain), 0, 1);
      return [`${indent}game.world.set_weather({ rain = ${rain.toFixed(2)}, snow = ${snow.toFixed(2)}, precipitation = ${precip.toFixed(2)}, humidity = ${humidity.toFixed(2)}, cloudiness = ${cloud.toFixed(2)}, cloud_density = ${cloud.toFixed(2)}, cloud_alpha = ${cloudAlpha.toFixed(2)}, fog = ${fog.toFixed(2)}, sun_brightness = ${sun.toFixed(2)}, wetness = ${wetness.toFixed(2)} })`];
    }
    case "show_toast":
      return [`${indent}bsx.ui.toast(${luaQuote(a.message)}, { title = ${luaQuote(a.title)} })`];
    case "log_message":
      return [`${indent}bsx.log(${luaQuote(a.message)})`];
    case "play_audio": {
      const vol = a.volume != null ? clampNum(finiteNum(a.volume, 1.0), 0, 4).toFixed(2) : "1.00";
      return [`${indent}bsx.audio.play(${luaQuote(a.path)}, { volume = ${vol} })`];
    }
    case "apply_appearance_preset": {
      const partKey = Math.round(finiteNum(a.part_key, 0));
      const modeVal = [-1, 0, 1].includes(Number(a.mode)) ? Number(a.mode) : 0;
      return [`${indent}game.appearance.apply_preset({ parts = { [${partKey}] = ${modeVal} } })`];
    }
    case "set_input_capture":
      return [`${indent}game.input.set_capture({ keyboard = ${a.keyboard ? "true" : "false"}, mouse = ${a.mouse ? "true" : "false"}, camera = ${a.camera ? "true" : "false"} })`];
    case "pet_summon":
      return [`${indent}game.pets.summon(${Math.max(1, Math.round(finiteNum(a.mercenary_no, 1)))})`];
    case "pet_dismiss":
      return [`${indent}game.pets.dismiss(${Math.max(1, Math.round(finiteNum(a.mercenary_no, 1)))})`];
    case "close_ui_panel": {
      const pname = (a.panel_name || "").trim();
      return pname ? [`${indent}game.ui.close_panel(${luaQuote(pname)})`] : [`${indent}game.ui.close_panel()`];
    }
    case "auto_pickup":
      return [`${indent}game.interaction.auto_pickup()`];
    case "spawn_vfx": {
      const path = (a.path || "").trim();
      if (!path) {
        warnings.push(`Rule '${ruleName}' has spawn_vfx with an empty .effect path`);
        return [`${indent}-- skipped spawn_vfx: empty .effect path`];
      }
      const tag = (a.tag || "").trim();
      const attach = a.attach_player !== false;
      const opts: string[] = [];
      if (attach) {
        opts.push("attach_actor = _pa");
        const socket = (a.socket || "").trim();
        if (socket) opts.push(`socket = ${luaQuote(socket)}`);
        const ox = finiteNum(a.offset_x, 0);
        const oy = finiteNum(a.offset_y, 0);
        const oz = finiteNum(a.offset_z, 0);
        if (ox !== 0 || oy !== 0 || oz !== 0) {
          opts.push(`offset = { x = ${ox.toFixed(2)}, y = ${oy.toFixed(2)}, z = ${oz.toFixed(2)} }`);
        }
      } else {
        const px = finiteNum(a.offset_x, 0);
        const py = finiteNum(a.offset_y, 0);
        const pz = finiteNum(a.offset_z, 0);
        opts.push(`pos = { x = ${px.toFixed(2)}, y = ${py.toFixed(2)}, z = ${pz.toFixed(2)} }`);
      }
      const rx = finiteNum(a.rx, 0);
      const ry = finiteNum(a.ry, 0);
      const rz = finiteNum(a.rz, 0);
      if (rx !== 0 || ry !== 0 || rz !== 0) {
        opts.push(`rot = { rx = ${rx.toFixed(2)}, ry = ${ry.toFixed(2)}, rz = ${rz.toFixed(2)} }`);
      }
      const scale = clampNum(finiteNum(a.scale, 1.0), 0.01, 50.0);
      opts.push(`scale = ${scale.toFixed(2)}`);
      if (a.speed != null && Number.isFinite(Number(a.speed))) {
        opts.push(`speed = ${clampNum(Number(a.speed), 0, 100).toFixed(2)}`);
      }
      if (a.looping != null) {
        opts.push(`looping = ${a.looping ? "true" : "false"}`);
      }
      if (a.duration != null && Number.isFinite(Number(a.duration)) && Number(a.duration) > 0) {
        opts.push(`duration = ${clampNum(Number(a.duration), 0, 3600).toFixed(2)}`);
      }
      const out: string[] = [`${indent}do`];
      if (attach) {
        out.push(`${indent}  local _pa = game and game.player and game.player()`);
        out.push(`${indent}  if _pa and game and game.vfx and game.vfx.spawn then`);
      } else {
        out.push(`${indent}  if game and game.vfx and game.vfx.spawn then`);
      }
      out.push(`${indent}    local _fx = game.vfx.spawn(${luaQuote(path)}, { ${opts.join(", ")} })`);
      out.push(`${indent}    if _fx then`);
      out.push(`${indent}      _last_vfx = _fx`);
      if (tag) {
        const qtag = luaQuote(tag);
        out.push(`${indent}      if _vfx_handles[${qtag}] and _vfx_handles[${qtag}]:alive() then _vfx_handles[${qtag}]:stop() end`);
        out.push(`${indent}      _vfx_handles[${qtag}] = _fx`);
      }
      out.push(`${indent}    end`);
      out.push(`${indent}  end`);
      out.push(`${indent}end`);
      return out;
    }
    case "vfx_playback": {
      const tag = (a.tag || "").trim();
      const lookup = tag ? `_vfx_handles[${luaQuote(tag)}]` : "_last_vfx";
      const out: string[] = [
        `${indent}do`,
        `${indent}  local _fx = ${lookup}`,
        `${indent}  if _fx and _fx:alive() then`,
      ];
      switch (a.op) {
        case "set_speed":
          out.push(`${indent}    _fx:set_speed(${clampNum(finiteNum(a.speed, 1.0), 0, 100).toFixed(2)})`);
          break;
        case "pause":
          out.push(`${indent}    _fx:pause()`);
          break;
        case "resume":
          out.push(`${indent}    _fx:resume()`);
          break;
        case "restart":
          out.push(`${indent}    _fx:restart()`);
          break;
        case "set_looping":
          out.push(`${indent}    _fx:set_looping(${a.looping ? "true" : "false"})`);
          break;
        case "stop":
          out.push(`${indent}    _fx:stop()`);
          if (tag) out.push(`${indent}    _vfx_handles[${luaQuote(tag)}] = nil`);
          out.push(`${indent}    if _last_vfx == _fx then _last_vfx = nil end`);
          break;
        default: {
          const unknownOp = String((a as { op?: unknown })?.op ?? "unknown").replace(/[\r\n]+/g, " ");
          const safeRule = String(ruleName ?? "").replace(/[\r\n]+/g, " ");
          warnings.push(`Rule '${safeRule}' has unsupported vfx_playback op '${unknownOp}'`);
          out.push(`${indent}    -- skipped unsupported vfx_playback op: ${unknownOp}`);
          break;
        }
      }
      out.push(`${indent}  end`);
      out.push(`${indent}end`);
      return out;
    }
    case "spawn_beam_vfx": {
      const path = (a.path || "").trim();
      if (!path) {
        warnings.push(`Rule '${ruleName}' has spawn_beam_vfx with an empty .effect path`);
        return [`${indent}-- skipped spawn_beam_vfx: empty .effect path`];
      }
      const tag = (a.tag || "").trim();
      const srcSocket = (a.source_socket || "").trim();
      const tgtSocket = (a.target_socket || "").trim();
      const range = clampNum(finiteNum(a.max_range, 25), 1, 200);
      const scale = clampNum(finiteNum(a.scale, 1.0), 0.01, 50.0);
      const opts: string[] = ["attach_actor = _pa"];
      if (srcSocket) opts.push(`socket = ${luaQuote(srcSocket)}`);
      opts.push("target_actor = _ta");
      if (tgtSocket) opts.push(`target_bone = ${luaQuote(tgtSocket)}`);
      opts.push(`scale = ${scale.toFixed(2)}`);
      if (a.duration != null && Number.isFinite(Number(a.duration)) && Number(a.duration) > 0) {
        opts.push(`duration = ${clampNum(Number(a.duration), 0, 3600).toFixed(2)}`);
      }
      const out: string[] = [
        `${indent}do`,
        `${indent}  local _pa = game and game.player and game.player()`,
        `${indent}  local _ta = nil`,
      ];
      if (a.target_mode === "target_or_nearby") {
        out.push(`${indent}  local _wt = game and game.world and game.world.target and game.world.target()`);
        out.push(`${indent}  if _wt and _wt.actor and _wt.actor.actor then _ta = _wt.actor.actor end`);
      }
      out.push(`${indent}  if not _ta then`);
      out.push(`${indent}    local _nb = game and game.actors and game.actors.nearby and game.actors.nearby(${range.toFixed(1)}, 1)`);
      out.push(`${indent}    if _nb and _nb[1] and _nb[1].actor then _ta = _nb[1].actor end`);
      out.push(`${indent}  end`);
      out.push(`${indent}  if _pa and _ta and game and game.vfx and game.vfx.spawn then`);
      out.push(`${indent}    local _fx = game.vfx.spawn(${luaQuote(path)}, { ${opts.join(", ")} })`);
      out.push(`${indent}    if _fx then`);
      out.push(`${indent}      _last_vfx = _fx`);
      if (tag) {
        const qtag = luaQuote(tag);
        out.push(`${indent}      if _vfx_handles[${qtag}] and _vfx_handles[${qtag}]:alive() then _vfx_handles[${qtag}]:stop() end`);
        out.push(`${indent}      _vfx_handles[${qtag}] = _fx`);
      }
      out.push(`${indent}    end`);
      out.push(`${indent}  end`);
      out.push(`${indent}end`);
      return out;
    }
    case "raycast_vfx": {
      const maxDist = clampNum(finiteNum(a.max_dist, 30.0), 0.1, 1000.0);
      const hasLayer = a.layer != null && Number.isFinite(Number(a.layer));
      const layerArg = hasLayer ? `, ${Math.max(0, Math.min(511, Math.round(Number(a.layer))))}` : "";
      const travelEffect = (a.travel_effect || "").trim();
      const impactEffect = (a.impact_effect || "").trim();
      const scale = clampNum(finiteNum(a.scale, 1.0), 0.01, 50.0);
      const durPart = a.duration != null && Number.isFinite(Number(a.duration)) && Number(a.duration) > 0
        ? `, duration = ${clampNum(Number(a.duration), 0, 3600).toFixed(2)}`
        : "";
      const out: string[] = [
        `${indent}do`,
        `${indent}  local _ox, _oy, _oz = nil, nil, nil`,
      ];
      if (a.mode === "dir" || a.origin_mode !== "custom") {
        out.push(`${indent}  local _dx, _dy, _dz = 0, 0, 1`);
      }
      if (a.origin_mode === "player_aim") {
        out.push(`${indent}  local _pp = game and game.player_position and game.player_position()`);
        out.push(`${indent}  local _cp = game and game.camera and game.camera.pose and game.camera.pose()`);
        out.push(`${indent}  if _pp then`);
        out.push(`${indent}    _ox, _oy, _oz = _pp.x, _pp.y + 1.2, _pp.z`);
        out.push(`${indent}    if _cp and _cp.valid then`);
        out.push(`${indent}      _dx, _dy, _dz = _cp.fwd_x, _cp.fwd_y, _cp.fwd_z`);
        out.push(`${indent}    else`);
        out.push(`${indent}      local _rad = math.rad(_pp.yaw_deg or 0)`);
        out.push(`${indent}      _dx, _dy, _dz = math.sin(_rad), 0, math.cos(_rad)`);
        out.push(`${indent}    end`);
        out.push(`${indent}  end`);
      } else if (a.origin_mode === "camera") {
        out.push(`${indent}  local _cp = game and game.camera and game.camera.pose and game.camera.pose()`);
        out.push(`${indent}  if _cp and _cp.valid then`);
        out.push(`${indent}    _ox, _oy, _oz = _cp.x, _cp.y, _cp.z`);
        out.push(`${indent}    _dx, _dy, _dz = _cp.fwd_x, _cp.fwd_y, _cp.fwd_z`);
        out.push(`${indent}  end`);
      } else {
        const ox = finiteNum(a.ox, 0);
        const oy = finiteNum(a.oy, 0);
        const oz = finiteNum(a.oz, 0);
        out.push(`${indent}  _ox, _oy, _oz = ${ox.toFixed(2)}, ${oy.toFixed(2)}, ${oz.toFixed(2)}`);
        if (a.mode === "dir") {
          const dx = finiteNum(a.dx, 0);
          const dy = finiteNum(a.dy, 0);
          const dz = finiteNum(a.dz, 1);
          out.push(`${indent}  _dx, _dy, _dz = ${dx.toFixed(3)}, ${dy.toFixed(3)}, ${dz.toFixed(3)}`);
        }
      }
      if (a.mode === "segment") {
        if (a.origin_mode === "custom") {
          const x2 = finiteNum(a.x2, 0);
          const y2 = finiteNum(a.y2, 0);
          const z2 = finiteNum(a.z2, 10);
          out.push(`${indent}  local _ex, _ey, _ez = ${x2.toFixed(2)}, ${y2.toFixed(2)}, ${z2.toFixed(2)}`);
          out.push(`${indent}  if _ox and ((_ex - _ox) ^ 2 + (_ey - _oy) ^ 2 + (_ez - _oz) ^ 2) > 1e-6 then`);
        } else {
          out.push(`${indent}  local _len = _ox and math.sqrt(_dx * _dx + _dy * _dy + _dz * _dz) or 0`);
          out.push(`${indent}  if _ox and _len > 1e-6 then`);
          out.push(`${indent}    local _ex = _ox + (_dx / _len) * ${maxDist.toFixed(2)}`);
          out.push(`${indent}    local _ey = _oy + (_dy / _len) * ${maxDist.toFixed(2)}`);
          out.push(`${indent}    local _ez = _oz + (_dz / _len) * ${maxDist.toFixed(2)}`);
        }
        out.push(`${indent}    local _rc = game and game.world and game.world.raycast_segment and game.world.raycast_segment(_ox, _oy, _oz, _ex, _ey, _ez${layerArg})`);
      } else {
        out.push(`${indent}  if _ox and (_dx * _dx + _dy * _dy + _dz * _dz) > 1e-12 then`);
        out.push(`${indent}    local _rc = game and game.world and game.world.raycast_dir and game.world.raycast_dir(_ox, _oy, _oz, _dx, _dy, _dz, ${maxDist.toFixed(2)}${layerArg})`);
      }
      if (travelEffect) {
        out.push(`${indent}    if game and game.vfx and game.vfx.spawn then`);
        out.push(`${indent}      local _tfx = game.vfx.spawn(${luaQuote(travelEffect)}, { pos = { x = _ox, y = _oy, z = _oz }, scale = ${scale.toFixed(2)}${durPart} })`);
        out.push(`${indent}      if _tfx then _last_vfx = _tfx end`);
        out.push(`${indent}    end`);
      }
      if (impactEffect) {
        out.push(`${indent}    if _rc and _rc.hit and game and game.vfx and game.vfx.spawn then`);
        out.push(`${indent}      local _ifx = game.vfx.spawn(${luaQuote(impactEffect)}, { pos = { x = _rc.x, y = _rc.y, z = _rc.z }, scale = ${scale.toFixed(2)}${durPart} })`);
        out.push(`${indent}      if _ifx then _last_vfx = _ifx end`);
        out.push(`${indent}    end`);
      }
      out.push(`${indent}  end`);
      out.push(`${indent}end`);
      return out;
    }
    case "combat_hitstop": {
      const dur = Math.round(clampNum(finiteNum(a.duration_ms, 80), 10, 2000));
      const sc = clampNum(finiteNum(a.scale ?? 0.08, 0.08), 0.01, 1.0);
      return [`${indent}game.combat.hitstop(${dur}, ${sc.toFixed(3)})`];
    }
    case "apply_buff": {
      const row = Math.round(clampNum(finiteNum(a.buff_row, 2), 0, 65534));
      const dur = Math.round(clampNum(finiteNum(a.duration_ms ?? 5000, 5000), 0, 86400000));
      if (a.skill_row != null && Number.isFinite(Number(a.skill_row))) {
        const sr = Math.round(clampNum(Number(a.skill_row), 0, 65534));
        return [`${indent}game.buffs.apply(${row}, ${dur}, nil, { skill_row = ${sr} })`];
      }
      return [`${indent}game.buffs.apply(${row}, ${dur})`];
    }
    case "remove_buff": {
      const uid = Math.round(clampNum(finiteNum(a.uid, 1), 1, 4294967295));
      return [`${indent}game.buffs.remove(${uid})`];
    }
    case "clear_buffs":
      return [`${indent}game.buffs.clear()`];
    case "combat_stat_bonus": {
      const sid = Math.round(clampNum(finiteNum(a.stat_id, 0), 0, 65534));
      const delta = Math.round(clampNum(finiteNum(a.delta, 0), -1000000000, 1000000000));
      return [`${indent}game.combat.set_stat_bonus(${sid}, ${delta})`];
    }
    case "add_groggy": {
      const amt = Math.round(clampNum(finiteNum(a.amount, 50), -2000000000, 2000000000));
      return [`${indent}game.actors.add_groggy(${amt})`];
    }
    case "apply_impulse": {
      const vx = finiteNum(a.vx, 0).toFixed(2);
      const vy = finiteNum(a.vy, 1).toFixed(2);
      const vz = finiteNum(a.vz, 0).toFixed(2);
      const sc = clampNum(finiteNum(a.scalar ?? 1.0, 1.0), 0, 100).toFixed(2);
      return [`${indent}game.actors.apply_impulse(${vx}, ${vy}, ${vz}, ${sc})`];
    }
    case "play_wwise_event": {
      const ev = (a.event_name || "").trim();
      if (!ev) {
        warnings.push(`Rule '${ruleName}' has play_wwise_event with an empty event_name`);
        return [`${indent}-- skipped play_wwise_event: empty event_name`];
      }
      return [`${indent}if game and game.audio and game.audio.post then pcall(game.audio.post, ${luaQuote(ev)}) end`];
    }
    case "set_resolution_scale": {
      const sc = clampNum(finiteNum(a.scale, 1.0), 0.25, 2.0);
      return [`${indent}game.render.set_resolution_scale(${sc.toFixed(2)})`];
    }
    case "set_camera_rig": {
      const fields: string[] = [];
      if (a.distance_scale != null) fields.push(`distance_scale = ${clampNum(finiteNum(a.distance_scale, 1.0), 0.25, 4.0).toFixed(2)}`);
      if (a.yaw_speed != null) fields.push(`yaw_speed = ${clampNum(finiteNum(a.yaw_speed, 1.0), 0.1, 5.0).toFixed(2)}`);
      if (a.pitch_speed != null) fields.push(`pitch_speed = ${clampNum(finiteNum(a.pitch_speed, 1.0), 0.1, 5.0).toFixed(2)}`);
      if (a.camera_shake != null) fields.push(`camera_shake = ${a.camera_shake ? "true" : "false"}`);
      if (fields.length === 0) fields.push("distance_scale = 1.00");
      return [`${indent}if game and game.camera and game.camera.set_rig then game.camera.set_rig({ ${fields.join(", ")} }) end`];
    }
    case "set_gamepad_camera": {
      const fields: string[] = [];
      if (a.sensitivity_x != null) fields.push(`sensitivity_x = ${clampNum(finiteNum(a.sensitivity_x, 1.0), 0.1, 5.0).toFixed(2)}`);
      if (a.sensitivity_y != null) fields.push(`sensitivity_y = ${clampNum(finiteNum(a.sensitivity_y, 1.0), 0.1, 5.0).toFixed(2)}`);
      if (a.inner_deadzone != null) fields.push(`inner_deadzone = ${clampNum(finiteNum(a.inner_deadzone, 0.15), 0.0, 0.6).toFixed(2)}`);
      if (a.curve != null) fields.push(`curve = ${clampNum(finiteNum(a.curve, 1.0), 0.25, 4.0).toFixed(2)}`);
      if (fields.length === 0) fields.push("sensitivity_x = 1.00");
      return [`${indent}if game and game.input and game.input.set_gamepad_camera then game.input.set_gamepad_camera({ ${fields.join(", ")} }) end`];
    }
    case "set_hud_letterbox": {
      const en = a.enabled ? "true" : "false";
      const sc = a.scale != null ? `, ${clampNum(finiteNum(a.scale, 1.0), 0.0, 4.0).toFixed(2)}` : "";
      return [`${indent}if game and game.ui and game.ui.set_letterbox then game.ui.set_letterbox(${en}${sc}) end`];
    }
    case "set_hud_element": {
      const name = (a.name || "").trim();
      if (!name) {
        warnings.push(`Rule '${ruleName}' has set_hud_element with an empty panel name`);
        return [`${indent}-- skipped set_hud_element: empty panel name`];
      }
      return [`${indent}if game and game.ui and game.ui.set_hud_element then game.ui.set_hud_element(${luaQuote(name)}, ${a.visible ? "true" : "false"}) end`];
    }
    case "set_blood": {
      const fields: string[] = [];
      if (a.decal_lifetime_scale != null) fields.push(`decal_lifetime_scale = ${clampNum(finiteNum(a.decal_lifetime_scale, 1.0), 0.05, 100.0).toFixed(2)}`);
      if (a.splatter_scale != null) fields.push(`splatter_scale = ${clampNum(finiteNum(a.splatter_scale, 1.0), 0.05, 10.0).toFixed(2)}`);
      if (a.pool_scale != null) fields.push(`pool_scale = ${clampNum(finiteNum(a.pool_scale, 1.0), 0.05, 10.0).toFixed(2)}`);
      if (a.pool_lifetime_scale != null) fields.push(`pool_lifetime_scale = ${clampNum(finiteNum(a.pool_lifetime_scale, 1.0), 0.1, 30.0).toFixed(2)}`);
      if (a.max_body_decals != null) fields.push(`max_body_decals = ${Math.round(clampNum(finiteNum(a.max_body_decals, 6), 6, 32))}`);
      if (a.droplet_count_scale != null) fields.push(`droplet_count_scale = ${clampNum(finiteNum(a.droplet_count_scale, 1.0), 0.05, 20.0).toFixed(2)}`);
      if (a.spray_velocity_scale != null) fields.push(`spray_velocity_scale = ${clampNum(finiteNum(a.spray_velocity_scale, 1.0), 0.0, 20.0).toFixed(2)}`);
      if (a.gravity_scale != null) fields.push(`gravity_scale = ${clampNum(finiteNum(a.gravity_scale, 1.0), -5.0, 10.0).toFixed(2)}`);
      if (a.sim_speed_scale != null) fields.push(`sim_speed_scale = ${clampNum(finiteNum(a.sim_speed_scale, 1.0), 0.05, 10.0).toFixed(2)}`);
      if (a.opacity_scale != null) fields.push(`opacity_scale = ${clampNum(finiteNum(a.opacity_scale, 1.0), 0.0, 10.0).toFixed(2)}`);
      if (a.decal_all_surfaces != null) fields.push(`decal_all_surfaces = ${a.decal_all_surfaces ? "true" : "false"}`);
      if (a.wetness_duration_scale != null) fields.push(`wetness_duration_scale = ${clampNum(finiteNum(a.wetness_duration_scale, 1.0), 0.05, 100.0).toFixed(2)}`);
      if (fields.length === 0) fields.push("decal_lifetime_scale = 1.00");
      return [`${indent}if game and game.blood and game.blood.set_settings then game.blood.set_settings({ ${fields.join(", ")} }) end`];
    }
    case "set_destruction": {
      const fields: string[] = [];
      if (a.persistent != null) fields.push(`persistent = ${a.persistent ? "true" : "false"}`);
      if (a.lifetime_scale != null) fields.push(`lifetime_scale = ${clampNum(finiteNum(a.lifetime_scale, 1.0), 0.05, 100.0).toFixed(2)}`);
      if (a.max_pieces != null) fields.push(`max_pieces = ${Math.round(clampNum(finiteNum(a.max_pieces, 100000), 100, 10000000))}`);
      if (a.fragility != null) fields.push(`fragility = ${Math.round(clampNum(finiteNum(a.fragility, 0), 0, 10))}`);
      if (a.easy_shatter != null) fields.push(`easy_shatter = ${a.easy_shatter ? "true" : "false"}`);
      if (a.world_gravity_scale != null) fields.push(`world_gravity_scale = ${clampNum(finiteNum(a.world_gravity_scale, 1.0), 0.0, 5.0).toFixed(2)}`);
      if (fields.length === 0) fields.push("persistent = true");
      return [`${indent}if game and game.physics and game.physics.set_destruction then game.physics.set_destruction({ ${fields.join(", ")} }) end`];
    }
    case "set_npc_collision":
      return [`${indent}if game and game.physics and game.physics.set_npc_collision then game.physics.set_npc_collision(${a.enabled ? "true" : "false"}) end`];
    case "set_ragdoll_tuning": {
      const fields: string[] = [];
      if (a.impulse_scale != null) fields.push(`impulse_scale = ${clampNum(finiteNum(a.impulse_scale, 1.0), 0.0, 10.0).toFixed(2)}`);
      if (a.instant_free_fall != null) fields.push(`instant_free_fall = ${a.instant_free_fall ? "true" : "false"}`);
      if (a.motor_stiffness != null) fields.push(`motor_stiffness = ${clampNum(finiteNum(a.motor_stiffness, 1.0), 0.0, 1.0).toFixed(2)}`);
      if (a.never_freeze != null) fields.push(`never_freeze = ${a.never_freeze ? "true" : "false"}`);
      if (a.unclamp_speed != null) fields.push(`unclamp_speed = ${a.unclamp_speed ? "true" : "false"}`);
      if (a.death_launch_scale != null) fields.push(`death_launch_scale = ${clampNum(finiteNum(a.death_launch_scale, 1.0), 0.0, 50.0).toFixed(2)}`);
      if (a.gravity_factor != null) fields.push(`gravity_factor = ${clampNum(finiteNum(a.gravity_factor, 1.0), -5.0, 10.0).toFixed(2)}`);
      if (a.linear_damping != null) fields.push(`linear_damping = ${clampNum(finiteNum(a.linear_damping, -1.0), -1.0, 50.0).toFixed(2)}`);
      if (a.angular_damping != null) fields.push(`angular_damping = ${clampNum(finiteNum(a.angular_damping, -1.0), -1.0, 50.0).toFixed(2)}`);
      if (a.corpse_lifetime_sec != null) fields.push(`corpse_lifetime_sec = ${clampNum(finiteNum(a.corpse_lifetime_sec, 10.0), 1.0, 3600.0).toFixed(1)}`);
      if (a.max_dead_bodies != null) fields.push(`max_dead_bodies = ${Math.round(clampNum(finiteNum(a.max_dead_bodies, 30), 5, 500))}`);
      if (fields.length === 0) fields.push("instant_free_fall = true");
      return [`${indent}if game and game.physics and game.physics.set_ragdoll_tuning then game.physics.set_ragdoll_tuning({ ${fields.join(", ")} }) end`];
    }
    case "trigger_ragdoll": {
      const validPresets = new Set(["keyframed", "dynamic", "pulse", "spring", "die", "freezing", "off"]);
      let presetExpr = "";
      if (typeof a.preset === "string" && validPresets.has(a.preset.toLowerCase())) {
        presetExpr = luaQuote(a.preset.toLowerCase());
      } else if (typeof a.preset === "number" && Number.isFinite(a.preset)) {
        presetExpr = String(Math.round(clampNum(a.preset, 0, 6)));
      } else if (a.preset_id != null && Number.isFinite(Number(a.preset_id))) {
        presetExpr = String(Math.round(clampNum(Number(a.preset_id), 0, 6)));
      }
      const hasActor = a.actor_key != null && Number.isFinite(Number(a.actor_key)) && Number(a.actor_key) > 0;
      const hasDur = a.duration_sec != null && Number.isFinite(Number(a.duration_sec)) && Number(a.duration_sec) > 0;
      const args: string[] = [];
      if (presetExpr || hasActor || hasDur) args.push(presetExpr || luaQuote("dynamic"));
      if (hasActor || hasDur) args.push(hasActor ? String(Math.max(0, Math.round(Number(a.actor_key)))) : "0");
      if (hasDur) args.push(clampNum(Number(a.duration_sec), 0.1, 600.0).toFixed(2));
      const callArgs = args.length > 0 ? ", " + args.join(", ") : "";
      return [`${indent}if game and game.physics and game.physics.trigger_ragdoll then pcall(game.physics.trigger_ragdoll${callArgs}) end`];
    }
    case "full_heal":
      return [
        `${indent}do`,
        `${indent}  local _pa = game and game.player and game.player()`,
        `${indent}  local _st = _pa and game.stats and game.stats.read and game.stats.read(_pa, 0)`,
        `${indent}  if _st and _st.max and _st.current and _st.max > _st.current then`,
        `${indent}    game.stats.add(0, math.min(1000000, math.max(1, math.floor(_st.max - _st.current))))`,
        `${indent}  end`,
        `${indent}end`,
      ];
    case "reset_weather":
      return [`${indent}game.world.reset_weather()`];
    case "weather_preset": {
      const PRESETS: Record<WeatherPresetKey, string> = {
        clear: "{ rain = 0.0, snow = 0.0, precipitation = 0.0, humidity = 0.20, cloudiness = 0.05, fog = 0.0, cloud_density = 0.0, cloud_alpha = 0.0, sun_brightness = 1.0, wetness = 0.0, dust = 0.0 }",
        partly_cloudy: "{ rain = 0.0, snow = 0.0, precipitation = 0.0, humidity = 0.42, cloudiness = 0.48, fog = 0.08, cloud_density = 0.42, cloud_alpha = 0.65, sun_brightness = 0.90, wetness = 0.0 }",
        overcast: "{ rain = 0.0, snow = 0.0, precipitation = 0.0, humidity = 0.65, cloudiness = 0.92, fog = 0.25, cloud_density = 0.85, cloud_alpha = 0.95, sun_brightness = 0.55, wetness = 0.0 }",
        dense_fog: "{ rain = 0.0, snow = 0.0, precipitation = 0.0, humidity = 0.85, cloudiness = 0.80, fog = 0.92, cloud_density = 0.72, cloud_alpha = 0.88, sun_brightness = 0.48, wetness = 0.10 }",
        light_rain: "{ rain = 0.45, snow = 0.0, precipitation = 0.45, humidity = 0.80, cloudiness = 0.88, wind_speed = 9, fog = 0.28, cloud_density = 0.78, cloud_alpha = 0.92, sun_brightness = 0.52, wetness = 0.55 }",
        storm: "{ rain = 1.0, snow = 0.0, precipitation = 1.0, humidity = 0.95, cloudiness = 1.0, wind_speed = 24, fog = 0.52, cloud_density = 0.92, cloud_alpha = 1.0, sun_brightness = 0.36, wetness = 1.0 }",
        snow: "{ snow = 0.90, rain = 0.0, precipitation = 0.90, humidity = 0.85, cloudiness = 0.92, wind_speed = 11, fog = 0.40, cloud_density = 0.80, cloud_alpha = 0.92, sun_brightness = 0.55 }",
        blizzard: "{ snow = 1.0, rain = 0.0, precipitation = 1.0, humidity = 0.92, cloudiness = 0.96, wind_speed = 20, fog = 0.60, cloud_density = 0.90, cloud_alpha = 0.96, sun_brightness = 0.42 }",
      };
      const body = PRESETS[a.preset] ?? PRESETS.overcast;
      return [`${indent}game.world.set_weather(${body})`];
    }
    case "toggle_godmode":
      return [
        `${indent}if game.gameplay then`,
        `${indent}  if game.gameplay.set_damage_taken then game.gameplay.set_damage_taken(${a.enabled ? "0.0" : "1.0"}) end`,
        `${indent}  if game.gameplay.set_no_fall_damage then game.gameplay.set_no_fall_damage(${a.enabled ? "true" : "false"}) end`,
        `${indent}end`,
      ];
    case "auto_eat_check": {
      const row = Math.max(0, Math.round(finiteNum(a.item_row, 1980)));
      const thr = clampNum(finiteNum(a.threshold_pct, 45), 5, 95);
      const cd = clampNum(finiteNum(a.cooldown_sec ?? 3.0, 3.0), 0.5, 60);
      return [
        `${indent}do`,
        `${indent}  local _now = os.clock()`,
        `${indent}  if (_now - (_last_eat_t or 0)) >= ${cd.toFixed(1)} then`,
        `${indent}    local _pa = game and game.player and game.player()`,
        `${indent}    local _hp = _pa and game.stats and game.stats.read and game.stats.read(_pa, 0)`,
        `${indent}    if _hp and _hp.max and _hp.max > 0 and ((_hp.current * 100.0 / _hp.max) <= ${thr.toFixed(1)}) then`,
        `${indent}      local _bag = game.inventory and game.inventory.list and game.inventory.list(256)`,
        `${indent}      if _bag and game.request and game.request.use_item then`,
        `${indent}        for _, _it in ipairs(_bag) do`,
        `${indent}          if _it and _it.row == ${row} and (_it.count or 1) > 0 then`,
        `${indent}            if game.request.use_item(_it.bucket, _it.index) then _last_eat_t = _now end`,
        `${indent}            break`,
        `${indent}          end`,
        `${indent}        end`,
        `${indent}      end`,
        `${indent}    end`,
        `${indent}  end`,
        `${indent}end`,
      ];
    }
    default: {
      const unknownKind = String((a as { kind?: unknown })?.kind ?? "unknown").replace(/[\r\n]+/g, " ");
      warnings.push(`Rule '${ruleName}' has unsupported action kind '${unknownKind}'`);
      return [`${indent}-- skipped unsupported action kind: ${unknownKind}`];
    }
  }
}

export function compileFlow(doc: FlowDocument): CompiledFlowResult {
  const caps = new Set<string>();
  const warnings: string[] = [];
  let needsChanges = false;
  const lines: string[] = [];

  const mcmIds = new Set<string>();
  const mcmSliderIds = new Set<string>();
  const mcmButtonIds = new Set<string>();
  const mcmHotkeyIds = new Set<string>();
  const usedMetrics = new Set<HudMetric>();
  const hudElements = Array.isArray(doc.hud_elements) ? doc.hud_elements : [];
  const hudSuppressMenus = doc.hud_suppress_menus !== false;

  const controls = doc.mcm_controls.map((c) => {
    const id = sanitizeIdent(c.id, "opt");
    if (mcmIds.has(id)) {
      warnings.push(`Duplicate sanitized MCM control ID '${id}' (from '${String(c.id).replace(/[\r\n]+/g, " ")}'); later control overwrites earlier key`);
    }
    mcmIds.add(id);
    if (c.kind === "slider") mcmSliderIds.add(id);
    else if (c.kind === "button") mcmButtonIds.add(id);
    else if (c.kind === "hotkey") mcmHotkeyIds.add(id);
    else if (c.kind === "live_readout") usedMetrics.add(c.metric);
    return { ...c, id };
  });

  const liveReadouts = controls.filter((c): c is Extract<typeof c, { kind: "live_readout" }> => c.kind === "live_readout");
  const hasPersistentCfg = controls.some((c) => c.kind === "checkbox" || c.kind === "slider" || c.kind === "hotkey");
  const hasButtons = mcmButtonIds.size > 0;
  const hasHotkeys = mcmHotkeyIds.size > 0;

  for (const h of hudElements) {
    usedMetrics.add(h.metric);
  }

  let metricNeedsApi8 = false;
  for (const metric of usedMetrics) {
    switch (metric) {
      case "hp":
      case "stamina":
      case "mp":
      case "zone":
        addCap(caps, "player");
        addCap(caps, "snapshots");
        break;
      case "target":
        addCap(caps, "player");
        addCap(caps, "snapshots");
        addCap(caps, "world");
        break;
      case "coords":
        addCap(caps, "player");
        addCap(caps, "positions");
        break;
      case "time":
        addCap(caps, "world");
        break;
      case "fps":
        metricNeedsApi8 = true;
        break;
    }
  }

  if (controls.length > 0 || hudElements.length > 0) {
    addCap(caps, "ui");
  }
  if (hudElements.length > 0 && hudSuppressMenus) {
    addCap(caps, "player");
    addCap(caps, "snapshots");
  }

  const activeRules = doc.rules.filter((r) => r.enabled);
  const needsApi10 = activeRules.some((r) => r.trigger.kind === "on_mount_changed" || r.trigger.kind === "on_grab_changed");
  if (needsApi10) addCap(caps, "snapshots");
  const usesHooks = activeRules.some((r) => r.trigger.kind === "on_hook" || r.actions.some((a) => a.kind === "add_hook"));
  const usesVfx = activeRules.some((r) => r.actions.some(actionUsesVfx));
  const usesAutoEat = activeRules.some((r) => r.actions.some((a) => a.kind === "auto_eat_check"));
  const usesGodmode = activeRules.some((r) => r.actions.some((a) => a.kind === "toggle_godmode"));
  for (const r of activeRules) {
    if (r.trigger.kind === "on_battle_start" || r.trigger.kind === "on_battle_end" || r.trigger.kind === "weapon_draw") {
      addCap(caps, "player");
      addCap(caps, "snapshots");
    }
    if (r.trigger.kind === "on_hook") {
      addCap(caps, "server_commands");
      needsChanges = true;
    }
    if (r.trigger.kind === "on_equip_change" || r.trigger.kind === "on_save_load") {
      addCap(caps, "world");
    }
    if (
      r.trigger.kind === "on_attack_hit" ||
      r.trigger.kind === "on_kill" ||
      r.trigger.kind === "on_just_action" ||
      r.trigger.kind === "on_groggy_changed" ||
      r.trigger.kind === "on_buff_applied" ||
      r.trigger.kind === "on_buff_removed"
    ) {
      addCap(caps, "combat");
      addCap(caps, "player");
      addCap(caps, "snapshots");
    }
    for (const c of r.conditions) collectConditionDeps(c, caps);
    for (const a of r.actions) {
      if (collectActionDeps(a, caps)) needsChanges = true;
    }
  }

  const safeModName = String(doc.mod_name ?? "").replace(/[\r\n]+/g, " ");
  lines.push(`-- Generated by CDAL Studio Visual Flow Builder for ${safeModName}`);
  lines.push(`-- Edit this visually in flow.json, or switch to Code mode if hand-editing.`);
  lines.push("");

  lines.push("local cfg = {");
  for (const c of controls) {
    if (c.kind === "checkbox") {
      lines.push(`  [${luaQuote(c.id)}] = bsx.config.bool('MCM', ${luaQuote(c.id)}, ${c.default_bool ? "true" : "false"}),`);
    } else if (c.kind === "slider") {
      const min = finiteNum(c.min, 0);
      const maxRaw = finiteNum(c.max, min + 1);
      const max = maxRaw > min ? maxRaw : min + 1;
      const defNum = clampNum(finiteNum(c.default_num, min), min, max);
      lines.push(`  [${luaQuote(c.id)}] = bsx.config.float('MCM', ${luaQuote(c.id)}, ${defNum.toFixed(3)}),`);
    } else if (c.kind === "hotkey") {
      lines.push(`  [${luaQuote(c.id)}] = bsx.config.string('MCM', ${luaQuote(c.id)}, ${luaQuote(c.default_hotkey || "f8")}),`);
    }
  }
  lines.push("}");
  lines.push("local active_hooks = {}");
  if (usesHooks) {
    lines.push("local _hook_warning = nil");
    lines.push("local function add_hook(channel, opts)");
    lines.push("  local handle, reason");
    lines.push("  if game.hooks and game.hooks.add then");
    lines.push("    handle, reason = game.hooks.add(channel, opts)");
    lines.push("  else");
    lines.push("    reason = 'Approve Changes in BSX Overlay to enable hooks'");
    lines.push("  end");
    lines.push("  if reason and reason ~= _hook_warning then bsx.log(reason) end");
    lines.push("  _hook_warning = reason");
    lines.push("  return handle");
    lines.push("end");
  }
  if (usesVfx) {
    lines.push("local _vfx_handles = {}");
    lines.push("local _last_vfx = nil");
  }
  if (usesAutoEat) {
    lines.push("local _last_eat_t = 0");
  }
  if (hasPersistentCfg) {
    lines.push("local _cfg_dirty = false");
    lines.push("local function _flush_cfg()");
    lines.push("  if _cfg_dirty and bsx.config and bsx.config.save then");
    lines.push("    _cfg_dirty = false");
    lines.push("    pcall(bsx.config.save)");
    lines.push("  end");
    lines.push("end");
    lines.push("local function _save_cfg()");
    lines.push("  if bsx.every then _cfg_dirty = true elseif bsx.config and bsx.config.save then pcall(bsx.config.save) end");
    lines.push("end");
    lines.push("if bsx.every then bsx.every(350, _flush_cfg) end");
  }
  if (hasButtons) {
    lines.push("local _on_btn = {}");
  }
  if (hasHotkeys) {
    lines.push("local _on_hk, _hk_handles = {}, {}");
    lines.push("local function _rebind_hk(id, key, persist)");
    lines.push("  if _hk_handles[id] then");
    lines.push("    pcall(function() _hk_handles[id]:off() end)");
    lines.push("    _hk_handles[id] = nil");
    lines.push("  end");
    lines.push("  local k = tostring(key or '')");
    lines.push("  if k ~= '' and k ~= 'none' and bsx.hotkey then");
    lines.push("    local ok, h = pcall(bsx.hotkey, k, function(e)");
    lines.push("      if e and not e['repeat'] and _on_hk[id] then");
    lines.push("        for _, fn in ipairs(_on_hk[id]) do fn() end");
    lines.push("      end");
    lines.push("    end)");
    lines.push("    if ok then _hk_handles[id] = h end");
    lines.push("  end");
    lines.push("  cfg[id] = k");
    lines.push("  if persist and bsx.config and bsx.config.set then");
    lines.push("    bsx.config.set('MCM', id, k)");
    lines.push("    _save_cfg()");
    lines.push("  end");
    lines.push("end");
  }
  if (usedMetrics.size > 0) {
    lines.push("local function _metric_text(m)");
    let first = true;
    const kw = () => {
      if (first) {
        first = false;
        return "if";
      }
      return "elseif";
    };
    if (usedMetrics.has("hp")) {
      lines.push(`  ${kw()} m == 'hp' then`);
      lines.push("    local p = game and game.player and game.player()");
      lines.push("    local st = p and game.stats and game.stats.read and game.stats.read(p, 0)");
      lines.push("    return st and st.max and string.format('%.0f / %.0f', st.current or 0, st.max) or '--'");
    }
    if (usedMetrics.has("stamina")) {
      lines.push(`  ${kw()} m == 'stamina' then`);
      lines.push("    local p = game and game.player and game.player()");
      lines.push("    local st = p and game.stats and game.stats.read and game.stats.read(p, 25)");
      lines.push("    return st and st.max and string.format('%.0f / %.0f', st.current or 0, st.max) or '--'");
    }
    if (usedMetrics.has("mp")) {
      lines.push(`  ${kw()} m == 'mp' then`);
      lines.push("    local p = game and game.player and game.player()");
      lines.push("    local st = p and game.stats and game.stats.read and game.stats.read(p, 26)");
      lines.push("    return st and st.max and string.format('%.0f / %.0f', st.current or 0, st.max) or '--'");
    }
    if (usedMetrics.has("coords")) {
      lines.push(`  ${kw()} m == 'coords' then`);
      lines.push("    local pos = game and game.player_position and game.player_position()");
      lines.push("    return pos and string.format('%.1f, %.1f, %.1f', pos.x or 0, pos.y or 0, pos.z or 0) or '--'");
    }
    if (usedMetrics.has("time")) {
      lines.push(`  ${kw()} m == 'time' then`);
      lines.push("    local gt = game and game.time and game.time()");
      lines.push("    return gt and string.format('%02d:%02d', gt.hour or 0, gt.minute or 0) or '--'");
    }
    if (usedMetrics.has("fps")) {
      lines.push(`  ${kw()} m == 'fps' then`);
      lines.push("    local sys = bsx.system and bsx.system.info and bsx.system.info()");
      lines.push("    return sys and sys.fps and string.format('%.0f', sys.fps) or '--'");
    }
    if (usedMetrics.has("target")) {
      lines.push(`  ${kw()} m == 'target' then`);
      lines.push("    local lt = game and game.world and game.world.target and game.world.target()");
      lines.push("    if not lt or not lt.actor then return 'None' end");
      lines.push("    local nm = lt.actor.display_name or lt.actor.character_name or ('#' .. tostring(lt.actor_key or 0))");
      lines.push("    local st = lt.actor.actor and game.stats and game.stats.read and game.stats.read(lt.actor.actor, 0)");
      lines.push("    if st and st.max and st.max > 0 then return string.format('%s (%.0f%%)', nm, (st.current or 0) * 100.0 / st.max) end");
      lines.push("    return nm");
    }
    if (usedMetrics.has("zone")) {
      lines.push(`  ${kw()} m == 'zone' then`);
      lines.push("    local ps = game and game.player_state and game.player_state()");
      lines.push("    if not ps then return '--' end");
      lines.push("    return ps.in_safe_zone and 'Safe Zone' or (ps.in_town and 'Town' or 'Field')");
    }
    lines.push("  end");
    lines.push("  return '--'");
    lines.push("end");
  }
  lines.push("");

  if (controls.length > 0) {
    if (liveReadouts.length > 0) {
      lines.push("local _ro_lbl = {}");
    }
    lines.push(`local panel = bsx.ui.panel(${luaQuote(doc.mcm_title || doc.mod_name)})`);
    lines.push("if panel then");
    for (const c of controls) {
      if (c.kind === "checkbox") {
        lines.push(`  panel:checkbox(${luaQuote(c.label)}, cfg[${luaQuote(c.id)}], function(v)`);
        lines.push(`    cfg[${luaQuote(c.id)}] = (v == true)`);
        lines.push(`    bsx.config.set('MCM', ${luaQuote(c.id)}, cfg[${luaQuote(c.id)}])`);
        lines.push(`    _save_cfg()`);
        lines.push(`  end)`);
      } else if (c.kind === "slider") {
        const min = finiteNum(c.min, 0);
        const maxRaw = finiteNum(c.max, min + 1);
        const max = maxRaw > min ? maxRaw : min + 1;
        const defNum = clampNum(finiteNum(c.default_num, min), min, max);
        lines.push(`  panel:slider(${luaQuote(c.label)}, ${min.toFixed(2)}, ${max.toFixed(2)}, cfg[${luaQuote(c.id)}], function(v)`);
        lines.push(`    cfg[${luaQuote(c.id)}] = tonumber(v) or ${defNum.toFixed(2)}`);
        lines.push(`    bsx.config.set('MCM', ${luaQuote(c.id)}, cfg[${luaQuote(c.id)}])`);
        lines.push(`    _save_cfg()`);
        lines.push(`  end)`);
      } else if (c.kind === "button") {
        lines.push(`  panel:button(${luaQuote(c.label)}, function()`);
        lines.push(`    local list = _on_btn[${luaQuote(c.id)}]`);
        lines.push("    if list then for _, fn in ipairs(list) do fn() end end");
        lines.push("  end)");
      } else if (c.kind === "hotkey") {
        lines.push(`  panel:hotkey(${luaQuote(c.label)}, cfg[${luaQuote(c.id)}], function(nk)`);
        lines.push(`    _rebind_hk(${luaQuote(c.id)}, nk, true)`);
        lines.push("  end)");
      } else if (c.kind === "live_readout") {
        lines.push(`  _ro_lbl[${luaQuote(c.id)}] = panel:text(${luaQuote(c.label)} .. ': --')`);
      }
    }
    if (liveReadouts.length > 0) {
      lines.push("  if bsx.every then");
      lines.push("    bsx.every(250, function()");
      lines.push("      if not (game and game.world_ready and game.world_ready()) then return end");
      for (const ro of liveReadouts) {
        lines.push(`      if _ro_lbl[${luaQuote(ro.id)}] then panel:set_text(_ro_lbl[${luaQuote(ro.id)}], ${luaQuote(ro.label)} .. ': ' .. _metric_text(${luaQuote(ro.metric)})) end`);
      }
      lines.push("    end)");
      lines.push("  end");
    }
    lines.push("end");
    lines.push("");
  }

  // Build per-rule evaluation & action helpers
  const worldReadyRules: { rule: FlowRule; fnName: string }[] = [];
  const intervalRules: { rule: FlowRule; fnName: string; intervalSec: number }[] = [];
  const hotkeyRules: { rule: FlowRule; fnName: string; hotkey: string }[] = [];
  const buttonRules: { controlId: string; fnName: string }[] = [];
  const mcmHotkeyRules: { controlId: string; fnName: string }[] = [];
  const battleStartRules: { rule: FlowRule; fnName: string }[] = [];
  const battleEndRules: { rule: FlowRule; fnName: string }[] = [];
  const equipRules: { rule: FlowRule; fnName: string }[] = [];
  const saveLoadRules: { rule: FlowRule; fnName: string }[] = [];
  const weaponDrawRules: { rule: FlowRule; fnName: string; state: "any" | "drawn" | "sheathed" }[] = [];
  const customEventRules: { eventName: string; fnName: string; interactionName?: string }[] = [];
  const hookSyncRules: { rule: FlowRule; condFnName: string; optsExpr: string; channel: string }[] = [];

  activeRules.forEach((rule, idx) => {
    const baseName = `rule_${idx + 1}_${sanitizeIdent(rule.name, "step")}`;
    const needPs = { val: false };
    const needTime = { val: false };
    const needActors = { val: false };
    const needUiState = { val: false };
    const condExprs = rule.conditions.map((c) =>
      renderConditionExpr(c, needPs, needTime, needActors, needUiState, mcmIds, warnings, rule.name),
    );
    const condLine = condExprs.length > 0 ? condExprs.join(" and ") : "true";

    if (rule.trigger.kind === "on_hook") {
      const tr = rule.trigger;
      const condFn = `check_${baseName}`;
      lines.push(`local function ${condFn}()`);
      if (needPs.val) lines.push("  local ps = game and game.player_state and game.player_state()");
      if (needTime.val) lines.push("  local gt = game and game.time and game.time()");
      if (needUiState.val) lines.push("  local ui_st = game and game.ui and game.ui.state and game.ui.state()");
      lines.push(`  return ${condLine}`);
      lines.push("end");
      lines.push("");
      let multExpr = finiteNum(tr.mult, 1).toFixed(3);
      if (tr.mult_mcm_id) {
        const sid = sanitizeIdent(tr.mult_mcm_id);
        if (mcmSliderIds.has(sid)) {
          multExpr = `cfg[${luaQuote(sid)}]`;
        } else {
          warnings.push(`Rule '${rule.name}' references missing MCM slider '${tr.mult_mcm_id}'`);
        }
      }
      const opts: string[] = [
        `mult = ${multExpr}`,
        `add = ${finiteNum(tr.add, 0).toFixed(3)}`,
        `priority = ${Math.round(finiteNum(tr.priority, 0))}`,
      ];
      if (tr.channel === "on_damage" && tr.target) opts.unshift(`target = ${luaQuote(tr.target)}`);
      hookSyncRules.push({
        rule,
        condFnName: condFn,
        optsExpr: `{ ${opts.join(", ")} }`,
        channel: tr.channel,
      });
      return;
    }

    const fnName = `run_${baseName}`;
    const bodyLines: string[] = [];
    bodyLines.push(`local function ${fnName}()`);
    if (needPs.val) bodyLines.push("  local ps = game and game.player_state and game.player_state()");
    if (needTime.val) bodyLines.push("  local gt = game and game.time and game.time()");
    if (needUiState.val) bodyLines.push("  local ui_st = game and game.ui and game.ui.state and game.ui.state()");
    if (condExprs.length > 0) {
      bodyLines.push(`  if not (${condLine}) then return end`);
    }
    for (const act of rule.actions) {
      bodyLines.push(...renderActionLines(act, "  ", "active_hooks", mcmSliderIds, warnings, rule.name));
    }
    bodyLines.push("end");
    bodyLines.push("");

    let knownTrigger = true;
    switch (rule.trigger.kind) {
      case "on_world_ready":
        worldReadyRules.push({ rule, fnName });
        break;
      case "on_frame_interval":
        intervalRules.push({ rule, fnName, intervalSec: Math.max(0.05, finiteNum(rule.trigger.interval_ms, 500) / 1000.0) });
        break;
      case "on_hotkey":
        hotkeyRules.push({ rule, fnName, hotkey: rule.trigger.hotkey || "f7" });
        break;
      case "on_button": {
        const cid = sanitizeIdent(rule.trigger.control_id);
        if (!mcmButtonIds.has(cid)) {
          warnings.push(`Rule '${rule.name}' references missing MCM button '${rule.trigger.control_id}'`);
        }
        buttonRules.push({ controlId: cid, fnName });
        break;
      }
      case "on_mcm_hotkey": {
        const cid = sanitizeIdent(rule.trigger.control_id);
        if (!mcmHotkeyIds.has(cid)) {
          warnings.push(`Rule '${rule.name}' references missing MCM hotkey '${rule.trigger.control_id}'`);
        }
        mcmHotkeyRules.push({ controlId: cid, fnName });
        break;
      }
      case "on_battle_start":
        battleStartRules.push({ rule, fnName });
        break;
      case "on_battle_end":
        battleEndRules.push({ rule, fnName });
        break;
      case "on_equip_change":
        equipRules.push({ rule, fnName });
        break;
      case "on_save_load":
        saveLoadRules.push({ rule, fnName });
        break;
      case "on_fishing_result":
        customEventRules.push({ eventName: "fishing_result", fnName });
        break;
      case "on_loot_pickup":
        customEventRules.push({ eventName: "loot_pickup", fnName });
        break;
      case "on_skill_learned":
        customEventRules.push({ eventName: "skill_learned", fnName });
        break;
      case "on_pet_summoned":
        customEventRules.push({ eventName: "pet_summoned", fnName });
        break;
      case "on_quest_dialogue":
        customEventRules.push({ eventName: "quest_dialogue", fnName });
        break;
      case "on_journal_unlocked":
        customEventRules.push({ eventName: "journal_unlocked", fnName });
        break;
      case "on_minigame_record":
        customEventRules.push({ eventName: "minigame_record", fnName });
        break;
      case "on_boss_rush_event":
        customEventRules.push({ eventName: "boss_rush_event", fnName });
        break;
      case "on_attack_hit":
        customEventRules.push({ eventName: "attack_hit", fnName });
        break;
      case "on_kill":
        customEventRules.push({ eventName: "kill", fnName });
        break;
      case "on_just_action":
        customEventRules.push({ eventName: "just_action", fnName });
        break;
      case "on_groggy_changed":
        customEventRules.push({ eventName: "groggy_changed", fnName });
        break;
      case "on_buff_applied":
        customEventRules.push({ eventName: "buff_applied", fnName });
        break;
      case "on_buff_removed":
        customEventRules.push({ eventName: "buff_removed", fnName });
        break;
      case "on_interaction_request":
      case "on_interaction_received":
      case "on_interaction_result":
        customEventRules.push({ eventName: rule.trigger.kind.slice(3), fnName, interactionName: rule.trigger.interaction_name });
        break;
      case "on_mount_changed":
      case "on_grab_changed":
        customEventRules.push({ eventName: rule.trigger.kind.slice(3), fnName });
        break;
      case "weapon_draw":
        weaponDrawRules.push({ rule, fnName, state: rule.trigger.state ?? "any" });
        break;
      default: {
        knownTrigger = false;
        const unknownTrig = String((rule.trigger as { kind?: unknown })?.kind ?? "unknown").replace(/[\r\n]+/g, " ");
        const safeRule = String(rule.name ?? "").replace(/[\r\n]+/g, " ");
        warnings.push(`Rule '${safeRule}' has unsupported trigger kind '${unknownTrig}'`);
        lines.push(`-- skipped rule '${safeRule}' with unsupported trigger kind: ${unknownTrig}`);
        lines.push("");
        break;
      }
    }
    if (knownTrigger) {
      lines.push(...bodyLines);
    }
  });

  if (worldReadyRules.length > 0) {
    lines.push("bsx.on('world_ready', function()");
    for (const r of worldReadyRules) {
      lines.push(`  ${r.fnName}()`);
    }
    lines.push("end)");
    lines.push("");
  }

  for (const r of hotkeyRules) {
    lines.push(`bsx.hotkey(${luaQuote(r.hotkey)}, function(e)`);
    lines.push("  if e and not e['repeat'] then");
    lines.push(`    ${r.fnName}()`);
    lines.push("  end");
    lines.push("end)");
  }
  if (hotkeyRules.length > 0) lines.push("");

  if (hasButtons) {
    for (const br of buttonRules) {
      const qid = luaQuote(br.controlId);
      lines.push(`_on_btn[${qid}] = _on_btn[${qid}] or {}; _on_btn[${qid}][#_on_btn[${qid}] + 1] = ${br.fnName}`);
    }
    if (buttonRules.length > 0) lines.push("");
  }

  if (hasHotkeys) {
    for (const hr of mcmHotkeyRules) {
      const qid = luaQuote(hr.controlId);
      lines.push(`_on_hk[${qid}] = _on_hk[${qid}] or {}; _on_hk[${qid}][#_on_hk[${qid}] + 1] = ${hr.fnName}`);
    }
    for (const c of controls) {
      if (c.kind === "hotkey") {
        lines.push(`_rebind_hk(${luaQuote(c.id)}, cfg[${luaQuote(c.id)}], false)`);
      }
    }
    lines.push("");
  }

  if (equipRules.length > 0) {
    lines.push("bsx.on('equip', function()");
    for (const r of equipRules) lines.push(`  ${r.fnName}()`);
    lines.push("end)");
    lines.push("");
  }

  if (saveLoadRules.length > 0) {
    lines.push("bsx.on('save_load', function()");
    for (const r of saveLoadRules) lines.push(`  ${r.fnName}()`);
    lines.push("end)");
    lines.push("");
  }

  for (const ev of customEventRules) {
    if (ev.eventName === "mount_changed" || ev.eventName === "grab_changed") {
      // Each layout is optional. Leave unrelated rules active on refusal.
      lines.push("do");
      lines.push(`  local ok, why = pcall(bsx.on, ${luaQuote(ev.eventName)}, ${ev.fnName})`);
      lines.push("  if not ok then bsx.log(tostring(why)) end");
      lines.push("end");
      continue;
    }
    if (ev.interactionName) {
      lines.push(`bsx.on(${luaQuote(ev.eventName)}, function(e)`);
      lines.push(`  if e.interaction_name == ${luaQuote(ev.interactionName)} then ${ev.fnName}() end`);
    } else {
      lines.push(`bsx.on(${luaQuote(ev.eventName)}, function()`);
      lines.push(`  ${ev.fnName}()`);
    }
    lines.push("end)");
  }
  if (customEventRules.length > 0) lines.push("");

  if (weaponDrawRules.length > 0) {
    lines.push("bsx.on('weapon_draw', function(e)");
    for (const r of weaponDrawRules) {
      if (r.state === "drawn") {
        lines.push(`  if e and e.drawn == true then ${r.fnName}() end`);
      } else if (r.state === "sheathed") {
        lines.push(`  if e and e.drawn == false then ${r.fnName}() end`);
      } else {
        lines.push(`  ${r.fnName}()`);
      }
    }
    lines.push("end)");
    lines.push("");
  }

  const needFrameLoop =
    intervalRules.length > 0 ||
    battleStartRules.length > 0 ||
    battleEndRules.length > 0 ||
    hookSyncRules.length > 0;

  if (needFrameLoop) {
    lines.push("local _world_up = (game and game.world_ready and game.world_ready()) == true");
    lines.push("local _prev_battle = nil");
    lines.push("local _last_hook_poll = 0");
    if (intervalRules.length > 0) {
      lines.push(`local _last_iv = { ${intervalRules.map(() => "0").join(", ")} }`);
    }
    hookSyncRules.forEach((_, idx) => {
      lines.push(`local _managed_hook_${idx + 1} = nil`);
    });
    lines.push("");
    lines.push("bsx.on('world_ready', function() _world_up = true end)");
    lines.push("bsx.on('frame', function()");
    lines.push("  if not _world_up then return end");
    lines.push("  local now = os.clock()");

    if (battleStartRules.length > 0 || battleEndRules.length > 0) {
      lines.push("  local ps = game and game.player_state and game.player_state()");
      lines.push("  local cur_b = ps and ps.in_battle");
      lines.push("  if cur_b ~= nil then");
      lines.push("    if cur_b == true and _prev_battle == false then");
      for (const r of battleStartRules) lines.push(`      ${r.fnName}()`);
      lines.push("    elseif cur_b == false and _prev_battle == true then");
      for (const r of battleEndRules) lines.push(`      ${r.fnName}()`);
      lines.push("    end");
      lines.push("    _prev_battle = cur_b");
      lines.push("  end");
    }

    intervalRules.forEach((r, idx) => {
      lines.push(`  if (now - _last_iv[${idx + 1}]) >= ${r.intervalSec.toFixed(3)} then`);
      lines.push(`    _last_iv[${idx + 1}] = now`);
      lines.push(`    ${r.fnName}()`);
      lines.push("  end");
    });

    if (hookSyncRules.length > 0) {
      lines.push("  if (now - _last_hook_poll) >= 0.250 then");
      lines.push("    _last_hook_poll = now");
      hookSyncRules.forEach((hr, idx) => {
        const hv = `_managed_hook_${idx + 1}`;
        lines.push(`    local want_${idx + 1} = ${hr.condFnName}()`);
        lines.push(`    if want_${idx + 1} and not ${hv} then`);
        lines.push(`      ${hv} = add_hook(${luaQuote(hr.channel)}, ${hr.optsExpr})`);
        lines.push(`    elseif (not want_${idx + 1}) and ${hv} then`);
        lines.push(`      local removed, reason = ${hv}:remove()`);
        lines.push(`      if removed or not reason then`);
        lines.push(`        ${hv} = nil`);
        lines.push(`      elseif reason ~= _hook_warning then`);
        lines.push(`        bsx.log(reason)`);
        lines.push(`      end`);
        lines.push(`      _hook_warning = reason`);
        lines.push(`    end`);
      });
      lines.push("  end");
    }

    lines.push("end)");
    lines.push("");
  }

  if (hudElements.length > 0) {
    lines.push("bsx.on('frame', function()");
    lines.push("  bsx.draw.clear()");
    lines.push("  if not (game and game.world_ready and game.world_ready()) then return end");
    if (hudSuppressMenus) {
      lines.push("  if game.in_cutscene and game.in_cutscene() then return end");
      lines.push("  local _ui = game.ui and game.ui.state and game.ui.state()");
      lines.push("  if _ui and (_ui.world_map_open or _ui.main_menu_open or _ui.menu_open) then return end");
    }
    lines.push("  local _sys = bsx.system and bsx.system.info and bsx.system.info()");
    lines.push("  local _vw = (_sys and _sys.viewport_w) or 1920");
    lines.push("  local _vh = (_sys and _sys.viewport_h) or 1080");
    for (const h of hudElements) {
      const x = clampNum(finiteNum(h.x_pct, 5), 0, 96);
      const y = clampNum(finiteNum(h.y_pct, 10), 0, 96);
      const sc = clampNum(finiteNum(h.scale ?? 1.0, 1.0), 0.6, 2.5);
      const col = /^#[0-9a-fA-F]{6}([0-9a-fA-F]{2})?$/.test(h.color || "")
        ? ((h.color || "").length === 7 ? `${h.color}FF` : h.color!)
        : "#F8FAFCFF";
      const lbl = (h.label || h.metric).trim();
      const textExpr = lbl
        ? `${luaQuote(`${lbl}: `)} .. _metric_text(${luaQuote(h.metric)})`
        : `_metric_text(${luaQuote(h.metric)})`;
      lines.push("  do");
      lines.push(`    local _hx, _hy = _vw * ${(x / 100).toFixed(4)}, _vh * ${(y / 100).toFixed(4)}`);
      lines.push(`    local _txt = ${textExpr}`);
      if (h.bg !== false) {
        lines.push(`    local _w = math.max(120, #_txt * ${(8.2 * sc).toFixed(1)} + 18)`);
        lines.push(`    bsx.draw.rect(_hx - 8, _hy - 4, _w, ${(22 * sc).toFixed(1)}, '#0B0E16C8', true)`);
      }
      lines.push(`    bsx.draw.text(_hx, _hy, _txt, ${luaQuote(col)}, ${sc.toFixed(2)}, 'sans', 'shadow')`);
      lines.push("  end");
    }
    lines.push("end)");
    lines.push("");
  }

  lines.push("function on_unload()");
  if (hasPersistentCfg) {
    lines.push("  _flush_cfg()");
  }
  if (hasHotkeys) {
    lines.push("  for _, _h in pairs(_hk_handles) do if _h and _h.off then pcall(function() _h:off() end) end end");
  }
  if (hudElements.length > 0) {
    lines.push("  if bsx and bsx.draw and bsx.draw.clear then pcall(bsx.draw.clear) end");
  }
  lines.push("  for _, h in ipairs(active_hooks) do if h and h.remove then h:remove() end end");
  if (usesGodmode) {
    lines.push("  if game and game.gameplay then");
    lines.push("    if game.gameplay.set_damage_taken then pcall(game.gameplay.set_damage_taken, 1.0) end");
    lines.push("    if game.gameplay.set_no_fall_damage then pcall(game.gameplay.set_no_fall_damage, false) end");
    lines.push("  end");
  }
  if (usesVfx) {
    lines.push("  if game and game.vfx and game.vfx.stop_all then pcall(game.vfx.stop_all) end");
    lines.push("  _vfx_handles = {}");
    lines.push("  _last_vfx = nil");
  }
  if (hookSyncRules.length > 0) {
    hookSyncRules.forEach((_, idx) => {
      lines.push(`  if _managed_hook_${idx + 1} then _managed_hook_${idx + 1}:remove(); _managed_hook_${idx + 1} = nil end`);
    });
  }
  lines.push("end");
  lines.push("");

  const order = ["player", "snapshots", "positions", "inventory", "definitions", "world", "ui", "hud", "camera", "combat", "blood", "physics", "server_commands"];
  const uses = Array.from(caps).sort((a, b) => {
    const ia = order.indexOf(a);
    const ib = order.indexOf(b);
    return (ia === -1 ? 99 : ia) - (ib === -1 ? 99 : ib) || a.localeCompare(b);
  });

  const API9_CHANNELS = new Set([
    "on_camera_distance",
    "on_camera_turn_speed",
    "on_gamepad_sensitivity",
    "on_blood_decal_lifetime",
    "on_blood_splatter_scale",
    "on_destruction_lifetime",
  ]);
  const API9_ACTIONS = new Set([
    "set_camera_rig",
    "set_gamepad_camera",
    "set_hud_letterbox",
    "set_hud_element",
    "set_blood",
    "set_destruction",
    "set_npc_collision",
    "set_ragdoll_tuning",
    "trigger_ragdoll",
  ]);
  const needsApi9 = activeRules.some((r) => {
    if (r.trigger.kind === "on_hook" && API9_CHANNELS.has(r.trigger.channel)) return true;
    for (const a of r.actions) {
      if (API9_ACTIONS.has(a.kind)) return true;
      if (a.kind === "add_hook" && API9_CHANNELS.has(a.channel)) return true;
    }
    return false;
  });

  const API8_TRIGGERS = new Set([
    "on_attack_hit",
    "on_kill",
    "on_just_action",
    "on_groggy_changed",
    "on_buff_applied",
    "on_buff_removed",
    "on_interaction_request",
    "on_interaction_received",
    "on_interaction_result",
  ]);
  const API8_GAMEPLAY_KEYS = new Set([
    ...API8_COMBAT_GAMEPLAY_KEYS,
    "hp_regen_scale",
    "stamina_regen_scale",
    "mp_regen_scale",
    "no_fall_damage",
    "day_speed",
    "fast_travel_anywhere",
    "resolution_scale",
  ]);
  const API8_ACTIONS = new Set([
    "combat_hitstop",
    "apply_buff",
    "remove_buff",
    "clear_buffs",
    "combat_stat_bonus",
    "add_groggy",
    "apply_impulse",
    "play_wwise_event",
    "set_resolution_scale",
    "toggle_godmode",
  ]);

  const API7_CHANNELS = new Set([
    "on_catch_quantity",
    "on_trap_chance",
    "on_parry_range",
    "on_wind",
    "on_conquest_gauge",
    "on_boss_rush_limit",
  ]);
  const API7_GAMEPLAY_KEYS = new Set([
    "parry_range_scale",
    "wind_scale",
    "conquest_gauge_scale",
    "trap_chance_scale",
    "boss_rush_limit_scale",
    "fish_catch_multiplier",
    "bug_catch_multiplier",
    "dragon_anywhere",
    "ignore_wanted_surcharge",
    "trails_enabled",
    "pet_loose_loot_blocked",
    "pet_body_loot_blocked",
    "minigame_ban_bypass",
    "mount_display_stamina_lock",
  ]);
  const API7_TRIGGERS = new Set([
    "on_fishing_result",
    "on_loot_pickup",
    "on_skill_learned",
    "on_pet_summoned",
    "on_quest_dialogue",
    "on_journal_unlocked",
    "on_minigame_record",
    "on_boss_rush_event",
    "weapon_draw",
  ]);

  const needsApi8 =
    hudElements.length > 0 ||
    metricNeedsApi8 ||
    activeRules.some((r) => {
      if (API8_TRIGGERS.has(r.trigger.kind)) return true;
      for (const c of r.conditions) {
        if (c.kind === "world_map_open" || c.kind === "main_menu_open" || c.kind === "menu_open") return true;
      }
      for (const a of r.actions) {
        if (API8_ACTIONS.has(a.kind)) return true;
        if (a.kind === "close_ui_panel" && !(a.panel_name || "").trim()) return true;
        if ((a.kind === "set_gameplay" || a.kind === "revert_gameplay") && API8_GAMEPLAY_KEYS.has(a.key)) {
          return true;
        }
      }
      return false;
    });

  const needsApi7 =
    liveReadouts.length > 0 ||
    activeRules.some((r) => {
    if (API7_TRIGGERS.has(r.trigger.kind)) return true;
    if (r.trigger.kind === "on_hook" && API7_CHANNELS.has(r.trigger.channel)) return true;
    for (const a of r.actions) {
      if (
        a.kind === "set_recipe_tweak" ||
        a.kind === "pet_summon" ||
        a.kind === "pet_dismiss" ||
        a.kind === "close_ui_panel" ||
        a.kind === "auto_pickup" ||
        a.kind === "spawn_vfx" ||
        a.kind === "vfx_playback" ||
        a.kind === "spawn_beam_vfx" ||
        a.kind === "raycast_vfx"
      ) {
        return true;
      }
      if ((a.kind === "set_gameplay" || a.kind === "revert_gameplay") && API7_GAMEPLAY_KEYS.has(a.key)) {
        return true;
      }
      if (a.kind === "add_hook" && API7_CHANNELS.has(a.channel)) return true;
    }
    return false;
  });

  const needsApi6 = activeRules.some((r) => {
    if (r.trigger.kind === "on_hook" && (r.trigger.channel === "on_item_cooldown" || r.trigger.channel === "on_loot_drop")) {
      return true;
    }
    for (const c of r.conditions) {
      if (c.kind === "buff_active" || c.kind === "quest_completed" || c.kind === "sublevel_gte" || c.kind === "faction_agreement") {
        return true;
      }
    }
    for (const a of r.actions) {
      if (a.kind === "set_store_tweak" || a.kind === "set_buff_tweak" || a.kind === "set_craft_tool_tweak") return true;
      if (a.kind === "set_item_tweak" && a.cooldown_ms != null) return true;
      if ((a.kind === "set_gameplay" || a.kind === "revert_gameplay") && (a.key === "item_cooldown_scale" || a.key === "loot_drop_scale")) return true;
      if (a.kind === "add_hook" && (a.channel === "on_item_cooldown" || a.channel === "on_loot_drop")) return true;
    }
    return false;
  });

  return {
    lua: lines.join("\n"),
    uses,
    changes: needsChanges,
    lua_api: needsApi10 ? 10 : needsApi9 ? 9 : needsApi8 ? 8 : needsApi7 ? 7 : needsApi6 ? 6 : 5,
    warnings,
  };
}
