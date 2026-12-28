import assert from "node:assert/strict";
import fs from "node:fs";
import path from "node:path";
import os from "node:os";
import { execFileSync } from "node:child_process";
import { fileURLToPath, pathToFileURL } from "node:url";
import { createRequire } from "node:module";

const require = createRequire(import.meta.url);
const ts = require("../node_modules/typescript");

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const repoRoot = path.resolve(__dirname, "../../..");

function loadTsModule(tsPath, deps = {}) {
  let source = fs.readFileSync(tsPath, "utf8");
  for (const [spec, tmpJs] of Object.entries(deps)) {
    source = source.replaceAll(`from "${spec}"`, `from "${pathToFileURL(tmpJs).href}"`);
  }
  const out = ts.transpileModule(source, {
    compilerOptions: {
      module: ts.ModuleKind.ESNext,
      target: ts.ScriptTarget.ES2022,
    },
  });
  const tmpFile = path.join(os.tmpdir(), `cdal_flow_test_${path.basename(tsPath, ".ts")}_${process.pid}.mjs`);
  fs.writeFileSync(tmpFile, out.outputText, "utf8");
  return tmpFile;
}

const schemaJs = loadTsModule(path.join(__dirname, "../src/lib/flow_schema.ts"));
const codegenJs = loadTsModule(path.join(__dirname, "../src/lib/flow_codegen.ts"), {
  "./flow_schema": schemaJs,
});

try {
  const schema = await import(pathToFileURL(schemaJs).href);
  const { compileFlow } = await import(pathToFileURL(codegenJs).href);

  // 1. Default flow compiles deterministically and derives minimal required capabilities.
  const def = schema.defaultFlowDocument("Smart Town Sprint");
  const c1 = compileFlow(def);
  const c2 = compileFlow(def);
  assert.equal(c1.lua, c2.lua, "codegen must be deterministic");
  assert.equal(c1.lua_api, 5);
  assert.equal(c1.changes, true);
  assert.deepEqual(c1.uses, ["player", "snapshots", "ui", "server_commands"]);
  assert.equal(c1.warnings.length, 0);
  assert.ok(c1.lua.includes("bsx.ui.panel('Smart Town Sprint')"));
  assert.ok(c1.lua.includes("if game.hooks and game.hooks.add then"));
  assert.ok(c1.lua.includes("_managed_hook_1 = add_hook('on_move_speed'"));
  assert.ok(c1.lua.includes("local removed, reason = _managed_hook_1:remove()"));
  assert.ok(c1.lua.includes("if removed or not reason then\n        _managed_hook_1 = nil"));

  // 2. Notification/read-only flow does NOT demand changes=true or server_commands.
  const toastOnly = {
    version: 1,
    mod_name: "Toast Reminder",
    mcm_controls: [],
    rules: [
      {
        id: "r1",
        name: "Battle start reminder",
        enabled: true,
        trigger: { kind: "on_battle_start" },
        conditions: [],
        actions: [{ kind: "show_toast", title: "Combat", message: "Watch stamina!" }],
      },
    ],
  };
  const cToast = compileFlow(toastOnly);
  assert.equal(cToast.changes, false);
  assert.ok(!cToast.uses.includes("server_commands"));
  assert.ok(cToast.uses.includes("player") && cToast.uses.includes("snapshots"));

  // 3. Comprehensive rule covering triggers, conditions, actions + verify parseFlowDocument.
  const complexRaw = JSON.stringify({
    version: 1,
    mod_name: "All In One Flow",
    mcm_controls: [
      { id: "active", kind: "checkbox", label: "Active", default_bool: true },
      { id: "spd", kind: "slider", label: "Speed", default_num: 1.5, min: 1.0, max: 3.0, step: 0.1 },
    ],
    rules: [
      {
        id: "r_hot",
        name: "Heal potion & teleport",
        enabled: true,
        trigger: { kind: "on_hotkey", hotkey: "f8" },
        conditions: [
          { kind: "mcm_bool", control_id: "active", expected: true },
          { kind: "in_battle", expected: false },
          { kind: "time_between", start_hour: 20, end_hour: 6 },
          { kind: "nearby_actors_gte", radius: 15, count: 1 },
        ],
        actions: [
          { kind: "set_gameplay", key: "move_speed", value: 1.5 },
          { kind: "give_item", row: 1980, count: 5 },
          { kind: "teleport", x: 100, y: 20, z: -50, yaw_deg: 90 },
          { kind: "apply_appearance_preset", part_key: 101, mode: 0 },
          { kind: "set_input_capture", keyboard: false, mouse: false, camera: false },
          { kind: "log_message", message: "flow fired" },
        ],
      },
      {
        id: "r_iv",
        name: "Periodic weather check",
        enabled: true,
        trigger: { kind: "on_frame_interval", interval_ms: 500 },
        conditions: [{ kind: "weight_level_gte", level: 1 }],
        actions: [{ kind: "set_weather", rain: 0.0, snow: 0.0, cloud: 0.2 }],
      },
    ],
  });
  const parsed = schema.parseFlowDocument(complexRaw);
  assert.equal(parsed.error, "");
  assert.ok(parsed.doc);
  const cComplex = compileFlow(parsed.doc);
  assert.ok(cComplex.uses.includes("positions"));
  assert.ok(cComplex.uses.includes("world"));
  assert.ok(cComplex.uses.includes("ui"));
  assert.ok(cComplex.uses.includes("server_commands"));

  // 4. Wave 15/16 API 6 rule auto-bumps lua_api to 6 and runs cleanly under mock-world.
  const api6Flow = schema.parseFlowDocument(JSON.stringify({
    version: 1,
    mod_name: "API 6 World Flow",
    mcm_controls: [],
    rules: [
      {
        id: "r_api6",
        name: "Quest & Sublevel Boost",
        enabled: true,
        trigger: { kind: "on_world_ready" },
        conditions: [
          { kind: "buff_active", buff_row: 2, expected: true },
          { kind: "quest_completed", quest_id: 1002, expected: true },
          { kind: "sublevel_gte", key: 101, level: 3 },
          { kind: "faction_agreement", faction_a: 1, faction_b: 2, expected: 4 },
        ],
        actions: [
          { kind: "set_gameplay", key: "item_cooldown_scale", value: 0.5 },
          { kind: "add_hook", channel: "on_loot_drop", mult: 2.5, add: 0, priority: 0 },
          { kind: "set_item_tweak", row: 1980, cooldown_ms: 250 },
          { kind: "set_store_tweak", row: 1, sell_percents: 200, buyable_stock_count: 50, is_blocked: false },
          { kind: "set_buff_tweak", row: 2, min_level: 1, max_level: 10, use_global_timer: false },
          { kind: "set_craft_tool_tweak", row: 1, is_blocked: false, fail_item_row: 1980 },
        ],
      },
    ],
  }));
  assert.equal(api6Flow.error, "");
  assert.ok(api6Flow.doc);
  const cApi6 = compileFlow(api6Flow.doc);
  assert.equal(cApi6.lua_api, 6);
  assert.equal(cApi6.changes, true);
  assert.ok(cApi6.lua.includes("game.buffs.active"));
  assert.ok(cApi6.lua.includes("game.quests.status"));
  assert.ok(cApi6.lua.includes("game.skills.sublevel"));
  assert.ok(cApi6.lua.includes("game.factions.agreement"));
  assert.ok(cApi6.lua.includes("game.tweaks.set_store"));

  // 5. Wave 22 API 7 rule auto-bumps lua_api to 7 and runs cleanly under mock-world.
  const api7Flow = schema.parseFlowDocument(JSON.stringify({
    version: 1,
    mod_name: "API 7 World Flow",
    mcm_controls: [],
    rules: [
      {
        id: "r_api7",
        name: "Angler & Pet Dispatch",
        enabled: true,
        trigger: { kind: "on_fishing_result" },
        conditions: [{ kind: "in_battle", expected: false }],
        actions: [
          { kind: "set_gameplay", key: "fish_catch_multiplier", value: 3 },
          { kind: "add_hook", channel: "on_wind", mult: 0.5, add: 0, priority: 0 },
          { kind: "set_recipe_tweak", row: 1, craft_tool_row: 2, material_count_scale: 0.5, apply_enchant_level: true },
          { kind: "pet_summon", mercenary_no: 88001 },
          { kind: "play_audio", path: "ding.wav", volume: 0.8 },
          { kind: "auto_pickup" },
        ],
      },
    ],
  }));
  assert.equal(api7Flow.error, "");
  assert.ok(api7Flow.doc);
  const cApi7 = compileFlow(api7Flow.doc);
  assert.equal(cApi7.lua_api, 7);
  assert.equal(cApi7.changes, true);
  assert.ok(cApi7.lua.includes("bsx.on('fishing_result'"));
  assert.ok(cApi7.lua.includes("game.tweaks.set_recipe(1"));
  assert.ok(cApi7.lua.includes("game.pets.summon(88001)"));
  assert.ok(cApi7.lua.includes("bsx.audio.play('ding.wav'"));
  assert.ok(cApi7.lua.includes("game.interaction.auto_pickup()"));

  // 5b. Read-only weapon_draw + read-only 3D raycast flow stays changes=false and never requires server_commands or vfx cap.
  const readOnlyRaycastFlow = schema.parseFlowDocument(JSON.stringify({
    version: 1,
    mod_name: "Weapon Draw Raycast Probe",
    mcm_controls: [],
    rules: [
      {
        id: "r_wd_ro",
        name: "Probe aim on weapon draw",
        enabled: true,
        trigger: { kind: "weapon_draw", state: "drawn" },
        conditions: [],
        actions: [
          { kind: "raycast_vfx", mode: "dir", origin_mode: "player_aim", max_dist: 40, layer: 0 },
        ],
      },
    ],
  }));
  assert.equal(readOnlyRaycastFlow.error, "");
  assert.ok(readOnlyRaycastFlow.doc);
  const cReadOnlyRaycast = compileFlow(readOnlyRaycastFlow.doc);
  assert.equal(cReadOnlyRaycast.lua_api, 7);
  assert.equal(cReadOnlyRaycast.changes, false);
  assert.deepEqual(cReadOnlyRaycast.uses, ["player", "snapshots", "positions", "world"]);
  assert.ok(!cReadOnlyRaycast.uses.includes("server_commands"));
  assert.ok(!cReadOnlyRaycast.uses.includes("vfx"));
  assert.ok(cReadOnlyRaycast.lua.includes("bsx.on('weapon_draw'"));
  assert.ok(cReadOnlyRaycast.lua.includes("game.world.raycast_dir"));
  assert.ok(!cReadOnlyRaycast.lua.includes("bsx.draw."));

  for (const event of ["mount_changed", "grab_changed"]) {
    const flow = compileFlow({ version: 1, mod_name: event, mcm_controls: [], rules: [
      { id: event, name: event, enabled: true, trigger: { kind: "on_" + event }, conditions: [], actions: [] },
    ] });
    assert.equal(flow.lua_api, 10);
    assert.equal(flow.changes, false);
    assert.deepEqual(flow.uses, ["snapshots"]);
    assert.ok(flow.lua.includes(`pcall(bsx.on, '${event}',`));
  }

  // 5c. Full Native VFX + Playback + Beam + Raycast Impact Flow (zero bsx.draw.*, no server_commands/vfx cap).
  const fullVfxFlow = schema.parseFlowDocument(JSON.stringify({
    version: 1,
    mod_name: "Native Spellcraft Flow",
    mcm_controls: [],
    rules: [
      {
        id: "r_draw_fx",
        name: "Blade aura and beam on draw",
        enabled: true,
        trigger: { kind: "weapon_draw", state: "drawn" },
        conditions: [],
        actions: [
          {
            kind: "spawn_vfx",
            path: "effect/weapon/fire_blade_aura.level.effect",
            tag: "blade",
            attach_player: true,
            socket: "Weapon_R",
            offset_x: 0,
            offset_y: 0.1,
            offset_z: 0,
            rx: 0,
            ry: 45,
            rz: 0,
            scale: 1.25,
            speed: 1.0,
            looping: true,
            duration: 5.0,
          },
          { kind: "vfx_playback", tag: "blade", op: "set_speed", speed: 0.75 },
          { kind: "vfx_playback", tag: "blade", op: "pause" },
          { kind: "vfx_playback", tag: "blade", op: "resume" },
          { kind: "vfx_playback", tag: "blade", op: "restart" },
          { kind: "vfx_playback", tag: "blade", op: "set_looping", looping: false },
          {
            kind: "spawn_beam_vfx",
            path: "effect/magic/lightning_arc.action.effect",
            tag: "beam",
            source_socket: "Bip01_R_Hand",
            target_mode: "target_or_nearby",
            target_socket: "Bip01_Spine2",
            max_range: 25,
            scale: 1.0,
            duration: 1.5,
          },
          {
            kind: "raycast_vfx",
            mode: "segment",
            origin_mode: "player_aim",
            max_dist: 30,
            travel_effect: "effect/magic/fireball_loop.level.effect",
            impact_effect: "effect/magic/fireball_hit.action.effect",
            scale: 1.1,
            duration: 2.0,
          },
        ],
      },
      {
        id: "r_sheathe_fx",
        name: "Stop blade aura on sheathe",
        enabled: true,
        trigger: { kind: "weapon_draw", state: "sheathed" },
        conditions: [],
        actions: [
          { kind: "vfx_playback", tag: "blade", op: "stop" },
        ],
      },
    ],
  }));
  assert.equal(fullVfxFlow.error, "");
  assert.ok(fullVfxFlow.doc);
  const cFullVfx = compileFlow(fullVfxFlow.doc);
  assert.equal(cFullVfx.lua_api, 7);
  assert.equal(cFullVfx.changes, true);
  assert.equal(cFullVfx.warnings.length, 0);
  assert.ok(!cFullVfx.uses.includes("server_commands"));
  assert.ok(!cFullVfx.uses.includes("vfx"));
  assert.ok(cFullVfx.lua.includes("bsx.on('weapon_draw'"));
  assert.ok(cFullVfx.lua.includes("game.vfx.spawn"));
  assert.ok(cFullVfx.lua.includes(":set_speed(0.75)"));
  assert.ok(cFullVfx.lua.includes(":pause()"));
  assert.ok(cFullVfx.lua.includes(":resume()"));
  assert.ok(cFullVfx.lua.includes(":restart()"));
  assert.ok(cFullVfx.lua.includes(":set_looping(false)"));
  assert.ok(cFullVfx.lua.includes("target_actor = _ta"));
  assert.ok(cFullVfx.lua.includes("game.world.raycast_segment"));
  assert.ok(cFullVfx.lua.includes("game.vfx.stop_all"));
  assert.ok(!cFullVfx.lua.includes("bsx.draw."));

  // 5d. Empty .effect path produces a deterministic warning, keeps changes=false, and omits VFX scaffolding.
  const emptyPathWarn = compileFlow({
    version: 1,
    mod_name: "Empty Path Guard",
    mcm_controls: [],
    rules: [
      {
        id: "r_empty",
        name: "Missing path",
        enabled: true,
        trigger: { kind: "on_world_ready" },
        conditions: [],
        actions: [
          { kind: "spawn_vfx", path: "   " },
          { kind: "spawn_beam_vfx", path: "" },
        ],
      },
    ],
  });
  assert.equal(emptyPathWarn.warnings.length, 2);
  assert.equal(emptyPathWarn.changes, false);
  assert.deepEqual(emptyPathWarn.uses, []);
  assert.ok(!emptyPathWarn.lua.includes("game.vfx.spawn("));
  assert.ok(!emptyPathWarn.lua.includes("_vfx_handles"));
  assert.ok(!emptyPathWarn.lua.includes("game.vfx.stop_all"));

  // 5e. Non-finite coordinates/angles/numeric fields across VFX and non-VFX nodes fall back safely.
  const nonFiniteCoordFlow = compileFlow({
    version: 1,
    mod_name: "Finite Coord Guard",
    mcm_controls: [
      { id: "bad_slider", kind: "slider", label: "Bad Slider", default_num: Number.NaN, min: Number.NEGATIVE_INFINITY, max: Number.POSITIVE_INFINITY, step: 0.1 },
    ],
    rules: [
      {
        id: "r_finite",
        name: "Sanitize NaN/Infinity",
        enabled: true,
        trigger: { kind: "on_frame_interval", interval_ms: Number.NaN },
        conditions: [
          { kind: "weight_level_gte", level: Number.NaN },
          { kind: "time_between", start_hour: Number.POSITIVE_INFINITY, end_hour: undefined },
          { kind: "nearby_actors_gte", radius: Number.NaN, count: Number.POSITIVE_INFINITY },
          { kind: "buff_active", buff_row: Number.NaN, expected: true },
          { kind: "quest_completed", quest_id: undefined, expected: true },
          { kind: "sublevel_gte", key: Number.NaN, level: Number.POSITIVE_INFINITY },
          { kind: "faction_agreement", faction_a: Number.NaN, faction_b: Number.POSITIVE_INFINITY, expected: undefined },
        ],
        actions: [
          { kind: "set_gameplay", key: "move_speed", value: Number.NaN },
          { kind: "set_item_tweak", row: Number.NaN, max_stack: Number.POSITIVE_INFINITY, cooldown_ms: Number.NaN },
          { kind: "set_store_tweak", row: Number.NaN, sell_percents: Number.POSITIVE_INFINITY, buyable_stock_count: Number.NaN },
          { kind: "set_buff_tweak", row: Number.NaN, min_level: Number.NaN, max_level: Number.POSITIVE_INFINITY },
          { kind: "set_craft_tool_tweak", row: Number.NaN, fail_item_row: Number.NaN },
          { kind: "set_recipe_tweak", row: Number.NaN, craft_tool_row: Number.NaN, material_count_scale: Number.POSITIVE_INFINITY },
          { kind: "add_hook", channel: "on_move_speed", mult: Number.NaN, add: Number.POSITIVE_INFINITY, priority: Number.NaN },
          { kind: "give_item", row: Number.NaN, count: Number.NEGATIVE_INFINITY },
          { kind: "teleport", x: Number.NaN, y: Number.POSITIVE_INFINITY, z: Number.NEGATIVE_INFINITY, yaw_deg: Number.NaN },
          { kind: "set_time", hour: Number.NaN, minute: Number.POSITIVE_INFINITY },
          { kind: "set_weather", rain: Number.NaN, snow: Number.POSITIVE_INFINITY, cloud: Number.NEGATIVE_INFINITY },
          { kind: "play_audio", path: "ding.wav", volume: Number.NaN },
          { kind: "apply_appearance_preset", part_key: Number.NaN, mode: 99 },
          { kind: "pet_summon", mercenary_no: Number.NaN },
          { kind: "pet_dismiss", mercenary_no: Number.POSITIVE_INFINITY },
          {
            kind: "spawn_vfx",
            path: "effect/weapon/fire_blade_aura.level.effect",
            attach_player: false,
            offset_x: Number.NaN,
            offset_y: Number.POSITIVE_INFINITY,
            offset_z: Number.NEGATIVE_INFINITY,
            rx: Number.NaN,
            ry: Number.POSITIVE_INFINITY,
            rz: 15,
            scale: Number.NaN,
          },
          {
            kind: "raycast_vfx",
            mode: "segment",
            origin_mode: "custom",
            ox: Number.NaN,
            oy: 2,
            oz: Number.POSITIVE_INFINITY,
            x2: Number.NEGATIVE_INFINITY,
            y2: 2,
            z2: Number.NaN,
          },
          {
            kind: "raycast_vfx",
            mode: "dir",
            origin_mode: "custom",
            ox: 0,
            oy: 2,
            oz: 0,
            dx: Number.NaN,
            dy: Number.POSITIVE_INFINITY,
            dz: Number.NEGATIVE_INFINITY,
          },
        ],
      },
      {
        id: "r_hook_nan",
        name: "Hook NaN guard",
        enabled: true,
        trigger: { kind: "on_hook", channel: "on_move_speed", mult: Number.NaN, add: Number.POSITIVE_INFINITY, priority: Number.NaN },
        conditions: [],
        actions: [],
      },
    ],
  });
  assert.ok(!nonFiniteCoordFlow.lua.includes("NaN"));
  assert.ok(!nonFiniteCoordFlow.lua.includes("Infinity"));
  assert.ok(!nonFiniteCoordFlow.lua.includes("undefined"));
  assert.ok(nonFiniteCoordFlow.lua.includes("pos = { x = 0.00, y = 0.00, z = 0.00 }"));
  assert.ok(nonFiniteCoordFlow.lua.includes("rot = { rx = 0.00, ry = 0.00, rz = 15.00 }"));
  assert.ok(nonFiniteCoordFlow.lua.includes("_ox, _oy, _oz = 0.00, 2.00, 0.00"));
  assert.ok(nonFiniteCoordFlow.lua.includes("local _ex, _ey, _ez = 0.00, 2.00, 10.00"));
  assert.ok(nonFiniteCoordFlow.lua.includes("_dx, _dy, _dz = 0.000, 0.000, 1.000"));

  // 5e-bis. Unknown trigger/condition/action/vfx_playback.op emit deterministic warnings and valid Lua.
  const unknownNodesFlow = compileFlow({
    version: 1,
    mod_name: "Unknown Nodes Guard",
    mcm_controls: [],
    rules: [
      {
        id: "r_unknown_trig",
        name: "Future trigger",
        enabled: true,
        trigger: { kind: "nonexistent_future_trigger" },
        conditions: [],
        actions: [{ kind: "log_message", message: "should not run" }],
      },
      {
        id: "r_unknown_cond_and_op",
        name: "Future cond and op",
        enabled: true,
        trigger: { kind: "on_world_ready" },
        conditions: [{ kind: "nonexistent_future_condition" }],
        actions: [{ kind: "vfx_playback", tag: "blade", op: "nonexistent_future_op" }],
      },
    ],
  });
  assert.equal(unknownNodesFlow.warnings.length, 3, `Expected 3 warnings, got: ${JSON.stringify(unknownNodesFlow.warnings)}`);
  assert.ok(unknownNodesFlow.warnings.some((w) => w.includes("nonexistent_future_trigger")));
  assert.ok(unknownNodesFlow.warnings.some((w) => w.includes("nonexistent_future_condition")));
  assert.ok(unknownNodesFlow.warnings.some((w) => w.includes("nonexistent_future_op")));
  assert.ok(!unknownNodesFlow.lua.includes("if not ()"), "Must never emit empty condition 'if not ()'");
  assert.ok(!unknownNodesFlow.lua.includes("run_rule_1_future_trigger"), "Must skip dead helper for unknown trigger");

  const unknownActionFlow = compileFlow({
    version: 1,
    mod_name: "Unknown Action Guard",
    mcm_controls: [],
    rules: [
      {
        id: "r_unknown",
        name: "Future action",
        enabled: true,
        trigger: { kind: "on_world_ready" },
        conditions: [],
        actions: [{ kind: "nonexistent_future_action", foo: 123 }],
      },
    ],
  });
  assert.equal(unknownActionFlow.warnings.length, 1);
  assert.ok(unknownActionFlow.warnings[0].includes("nonexistent_future_action"));
  assert.ok(unknownActionFlow.lua.includes("-- skipped unsupported action kind: nonexistent_future_action"));

  // 5g. Mod name newline injection & control character escaping in luaQuote.
  const injFlow = compileFlow({
    version: 1,
    mod_name: "Evil\nbsx.log('LUA_INJECTED_FROM_MOD_NAME')\n--",
    mcm_controls: [],
    rules: [
      {
        id: "r_ctl",
        name: "Control chars",
        enabled: true,
        trigger: { kind: "on_world_ready" },
        conditions: [],
        actions: [{ kind: "log_message", message: "safe\x00\x01\r\n\tok" }],
      },
    ],
  });
  const injLines = injFlow.lua.split("\n");
  assert.ok(injLines[0].startsWith("-- Generated by CDAL Studio Visual Flow Builder for Evil "));
  assert.ok(!injLines[1].includes("LUA_INJECTED_FROM_MOD_NAME"));
  assert.ok(injFlow.lua.includes("\\000\\001\\r\\n\\tok"));

  // 5h. Duplicate sanitized MCM control IDs emit a deterministic warning.
  const dupMcmFlow = compileFlow({
    version: 1,
    mod_name: "Dup MCM Guard",
    mcm_controls: [
      { id: "my-opt", kind: "checkbox", label: "Opt A", default_bool: true },
      { id: "my opt", kind: "checkbox", label: "Opt B", default_bool: false },
    ],
    rules: [],
  });
  assert.equal(dupMcmFlow.warnings.length, 1);
  assert.ok(dupMcmFlow.warnings[0].includes("Duplicate sanitized MCM control ID 'my_opt'"));

  // 5i. spawn_beam_vfx codegen structure for both target_mode values.
  const beamFlow = compileFlow({
    version: 1,
    mod_name: "Beam Tether Flow",
    mcm_controls: [],
    rules: [
      {
        id: "r_beam_tgt",
        name: "Beam target_or_nearby",
        enabled: true,
        trigger: { kind: "weapon_draw", state: "drawn" },
        conditions: [],
        actions: [
          {
            kind: "spawn_beam_vfx",
            path: "effect/magic/lightning_arc.action.effect",
            tag: "b1",
            source_socket: "Bip01_R_Hand",
            target_mode: "target_or_nearby",
            target_socket: "Bip01_Spine2",
            max_range: 30,
            scale: 1.2,
            duration: 2.0,
          },
          {
            kind: "spawn_beam_vfx",
            path: "effect/magic/lightning_arc.action.effect",
            tag: "b2",
            target_mode: "nearby",
            max_range: 18,
          },
        ],
      },
    ],
  });
  assert.equal(beamFlow.warnings.length, 0);
  assert.ok(beamFlow.lua.includes("_wt.actor.actor"));
  assert.ok(beamFlow.lua.includes("game.actors.nearby(30.0, 1)"));
  assert.ok(beamFlow.lua.includes("game.actors.nearby(18.0, 1)"));
  assert.ok(beamFlow.lua.includes("target_actor = _ta"));
  assert.ok(beamFlow.lua.includes("target_bone = 'Bip01_Spine2'"));

  // 5f. Positive MockWorld execution flow: attach_player=false + camera/custom origins + log_message.
  const mockExecFlow = schema.parseFlowDocument(JSON.stringify({
    version: 1,
    mod_name: "MockWorld VFX Raycast Exec",
    mcm_controls: [],
    rules: [
      {
        id: "r_mock_exec",
        name: "Execute VFX and raycasts on weapon draw",
        enabled: true,
        trigger: { kind: "weapon_draw", state: "drawn" },
        conditions: [],
        actions: [
          {
            kind: "spawn_vfx",
            path: "effect/weapon/fire_blade_aura.level.effect",
            tag: "aura",
            attach_player: false,
            offset_x: 0,
            offset_y: 1.5,
            offset_z: 0,
            rx: 0,
            ry: 45,
            rz: 0,
            scale: 1.25,
            looping: true,
            duration: 5.0,
          },
          { kind: "vfx_playback", tag: "aura", op: "set_speed", speed: 0.75 },
          { kind: "vfx_playback", tag: "aura", op: "pause" },
          { kind: "vfx_playback", tag: "aura", op: "resume" },
          { kind: "vfx_playback", tag: "aura", op: "restart" },
          { kind: "vfx_playback", tag: "aura", op: "set_looping", looping: false },
          {
            kind: "raycast_vfx",
            mode: "dir",
            origin_mode: "camera",
            max_dist: 40,
            travel_effect: "effect/magic/fireball_loop.level.effect",
            impact_effect: "effect/magic/fireball_hit.action.effect",
            scale: 1.0,
            duration: 5.0,
          },
          {
            kind: "raycast_vfx",
            mode: "segment",
            origin_mode: "custom",
            ox: 0,
            oy: 2,
            oz: 0,
            x2: 25,
            y2: 2,
            z2: 0,
            travel_effect: "effect/magic/ice_frost_nova.action.effect",
            impact_effect: "effect/magic/lightning_arc.action.effect",
            scale: 1.0,
            duration: 5.0,
          },
          { kind: "log_message", message: "MOCK_VFX_FLOW_EXECUTED" },
        ],
      },
    ],
  }));
  assert.equal(mockExecFlow.error, "");
  assert.ok(mockExecFlow.doc);
  const cMockExec = compileFlow(mockExecFlow.doc);
  assert.equal(cMockExec.lua_api, 7);
  assert.equal(cMockExec.changes, true);
  assert.equal(cMockExec.warnings.length, 0);
  assert.ok(!cMockExec.lua.includes("bsx.draw."));

  // 6. Flow Builder 2.0: MCM button/hotkey/live_readout, macro actions, volumetric weather, and 2D HUD Canvas.
  const flow2Doc = schema.parseFlowDocument(JSON.stringify({
    version: 1,
    mod_name: "Flow 2.0 Showcase",
    mcm_title: "Flow 2.0 Panel",
    hud_suppress_menus: true,
    hud_elements: [
      { id: "h_hp", label: "HP", metric: "hp", x_pct: 4, y_pct: 8, color: "#F8FAFC", scale: 1.0, bg: true },
      { id: "h_fps", label: "FPS", metric: "fps", x_pct: 4, y_pct: 14, color: "#93C5FD", scale: 0.9, bg: false },
    ],
    mcm_controls: [
      { id: "heal_btn", kind: "button", label: "Heal Now" },
      { id: "god_hk", kind: "hotkey", label: "God Mode Hotkey", default_hotkey: "f8" },
      { id: "st_ro", kind: "live_readout", label: "Stamina", metric: "stamina" },
      { id: "tgt_ro", kind: "live_readout", label: "Target", metric: "target" },
    ],
    rules: [
      {
        id: "r_btn",
        name: "Heal & Storm",
        enabled: true,
        trigger: { kind: "on_button", control_id: "heal_btn" },
        conditions: [],
        actions: [
          { kind: "full_heal" },
          { kind: "weather_preset", preset: "storm" },
          { kind: "set_weather", rain: 0.6, snow: 0.0, cloud: 0.85 },
          { kind: "reset_weather" },
        ],
      },
      {
        id: "r_hk2",
        name: "Toggle God",
        enabled: true,
        trigger: { kind: "on_mcm_hotkey", control_id: "god_hk" },
        conditions: [],
        actions: [{ kind: "toggle_godmode", enabled: true }],
      },
      {
        id: "r_eat",
        name: "Auto Eat",
        enabled: true,
        trigger: { kind: "on_frame_interval", interval_ms: 500 },
        conditions: [],
        actions: [{ kind: "auto_eat_check", item_row: 1980, threshold_pct: 45, cooldown_sec: 3.0 }],
      },
    ],
  }));
  assert.equal(flow2Doc.error, "");
  const cFlow2 = compileFlow(flow2Doc.doc);
  assert.equal(cFlow2.warnings.length, 0, `Unexpected warnings: ${cFlow2.warnings.join("; ")}`);
  assert.equal(cFlow2.lua_api, 8);
  assert.equal(cFlow2.changes, true);
  assert.ok(cFlow2.uses.includes("ui") && cFlow2.uses.includes("inventory") && cFlow2.uses.includes("world"));
  assert.ok(cFlow2.lua.includes("panel:button('Heal Now'"));
  assert.ok(cFlow2.lua.includes("panel:hotkey('God Mode Hotkey'"));
  assert.ok(cFlow2.lua.includes("_metric_text('stamina')"));
  assert.ok(cFlow2.lua.includes("game.stats.read(p, 25)"));
  assert.ok(cFlow2.lua.includes("game.request.use_item(_it.bucket, _it.index)"));
  assert.ok(cFlow2.lua.includes("cloud_density = 0.85, cloud_alpha = 0.98"));
  assert.ok(cFlow2.lua.includes("_ui.world_map_open or _ui.main_menu_open or _ui.menu_open"));
  assert.ok(cFlow2.lua.includes("bsx.draw.rect(") && cFlow2.lua.includes("bsx.draw.text("));
  assert.ok(cFlow2.lua.includes("set_no_fall_damage, false"));

  const interactions = ["interaction_request", "interaction_received", "interaction_result"];
  const interactionFlow = compileFlow({
    version: 1, mod_name: "Interaction names", mcm_controls: [],
    rules: interactions.map((event, i) => ({
      id: event, name: event, enabled: true, conditions: [],
      trigger: { kind: "on_" + event, interaction_name: i === 0 ? "" : "Dog_Stroke" },
      actions: [{ kind: "log_message", message: event }],
    })),
  });
  assert.equal(interactionFlow.lua_api, 8);
  assert.equal(interactionFlow.changes, false);
  assert.ok(interactionFlow.lua.includes("bsx.on('interaction_request', function()"));
  for (const event of interactions.slice(1)) {
    assert.ok(interactionFlow.lua.includes(`bsx.on('${event}', function(e)\n  if e.interaction_name == 'Dog_Stroke' then`));
  }

  // 7. Execute generated Lua under real bsx-lua-run.exe --mock-world --fast --weapon-draw!
  const runner = path.join(repoRoot, "build/bsx/lua/Release/bsx-lua-run.exe");
  if (fs.existsSync(runner)) {
    const runMock = (name, compiled, extraLua = "", seconds = "0.2") => {
      const tmpMod = fs.mkdtempSync(path.join(os.tmpdir(), "cdal_flow_mock_"));
      try {
        fs.writeFileSync(
          path.join(tmpMod, "script.json"),
          JSON.stringify(
            {
              name,
              version: "1.0.0",
              lua_api: compiled.lua_api,
              changes: compiled.changes,
              uses: compiled.uses,
            },
            null,
            2,
          ),
          "utf8",
        );
        fs.writeFileSync(path.join(tmpMod, "main.lua"), compiled.lua + (extraLua ? `\n${extraLua}\n` : ""), "utf8");
        const out = execFileSync(
          runner,
          [tmpMod, "--mock-world", "--fast", "--weapon-draw", "--seconds", seconds, "--set", "Lua/ServerCommands=1", "--set", "Lua/SnapshotProvider=1"],
          {
            encoding: "utf8",
            stdio: ["ignore", "pipe", "pipe"],
          },
        );
        assert.ok(
          !out.includes("syntax error") && !out.includes("attempt to") && !out.includes("disabled until reload") && !out.includes("): off") && !out.includes("last error:"),
          `Unexpected runtime output for ${name}: ${out}`,
        );
        return out;
      } finally {
        fs.rmSync(tmpMod, { recursive: true, force: true });
      }
    };

    for (const [name, compiled] of [
      ["Smart Town Sprint", c1],
      ["Toast Reminder", cToast],
      ["All In One Flow", cComplex],
      ["API 6 World Flow", cApi6],
      ["API 7 World Flow", cApi7],
      ["Interaction names", interactionFlow],
      ["Weapon Draw Raycast Probe", cReadOnlyRaycast],
      ["Native Spellcraft Flow", cFullVfx],
      ["Finite Coord Guard", nonFiniteCoordFlow],
      ["Unknown Nodes Guard", unknownNodesFlow],
      ["Beam Tether Flow", beamFlow],
    ]) {
      runMock(name, compiled);
    }

    // API 8 Combat, Buff, Audio & Render Flow compilation + MockWorld execution
    const api8Flow = {
      version: 1,
      mod_name: "API 8 Combat Flow",
      mcm_controls: [{ id: "combat_on", kind: "checkbox", label: "Combat Flow Active", default_bool: true }],
      rules: [
        {
          id: "r_hitstop",
          name: "Hitstop on hit",
          enabled: true,
          trigger: { kind: "on_attack_hit" },
          conditions: [{ kind: "mcm_bool", control_id: "combat_on", expected: true }],
          actions: [
            { kind: "combat_hitstop", duration_ms: 60, scale: 0.08 },
            { kind: "combat_stat_bonus", stat_id: 120, delta: 250000 },
            { kind: "log_message", message: "API8_HIT_TRIGGERED" },
          ],
        },
        {
          id: "r_kill_buff",
          name: "Buff on kill",
          enabled: true,
          trigger: { kind: "on_kill" },
          conditions: [],
          actions: [
            { kind: "apply_buff", buff_row: 2, duration_ms: 4000, skill_row: 5 },
            { kind: "add_groggy", amount: 25 },
          ],
        },
        {
          id: "r_just",
          name: "Just guard impulse and speed",
          enabled: true,
          trigger: { kind: "on_just_action" },
          conditions: [],
          actions: [
            { kind: "set_gameplay", key: "attack_speed_scale", value: 1.25 },
            { kind: "apply_impulse", vx: 0, vy: 1, vz: 0, scalar: 2.0 },
            { kind: "play_wwise_event", event_name: "Play_Just_Guard" },
            { kind: "set_resolution_scale", scale: 0.9 },
            { kind: "close_ui_panel", panel_name: "" },
          ],
        },
        {
          id: "r_events",
          name: "Buff and groggy observers",
          enabled: true,
          trigger: { kind: "on_buff_applied" },
          conditions: [],
          actions: [{ kind: "log_message", message: "API8_BUFF_APPLIED" }],
        },
      ],
    };
    const cApi8 = compileFlow(api8Flow);
    assert.equal(cApi8.lua_api, 8, `expected lua_api 8, got ${cApi8.lua_api}`);
    assert.equal(cApi8.changes, true);
    assert.ok(cApi8.uses.includes("combat") && cApi8.uses.includes("server_commands") && cApi8.uses.includes("world"));
    assert.ok(cApi8.lua.includes("bsx.on('attack_hit'"));
    assert.ok(cApi8.lua.includes("bsx.on('kill'"));
    assert.ok(cApi8.lua.includes("bsx.on('just_action'"));
    assert.ok(cApi8.lua.includes("bsx.on('buff_applied'"));
    assert.ok(cApi8.lua.includes("game.combat.hitstop(60, 0.080)"));
    assert.ok(cApi8.lua.includes("game.buffs.apply(2, 4000, nil, { skill_row = 5 })"));
    assert.ok(cApi8.lua.includes("game.actors.add_groggy(25)"));
    assert.ok(cApi8.lua.includes("game.actors.apply_impulse(0.00, 1.00, 0.00, 2.00)"));
    assert.ok(cApi8.lua.includes("game.audio.post, 'Play_Just_Guard'"));
    assert.ok(cApi8.lua.includes("game.render.set_resolution_scale(0.90)"));
    assert.ok(cApi8.lua.includes("game.ui.close_panel()"));
    runMock("API 8 Combat Flow", cApi8, "", "0.25");

    const injOut = runMock("Injection Guard", injFlow);
    assert.ok(!injOut.includes("LUA_INJECTED_FROM_MOD_NAME"), `Mod name injection executed!\n${injOut}`);
    assert.ok(injOut.includes("safe"), `Expected control-char log in:\n${injOut}`);

    const execOut = runMock("MockWorld VFX Raycast Exec", cMockExec, "", "0.25");
    assert.ok(
      execOut.includes("MOCK_VFX_FLOW_EXECUTED"),
      `Expected positive bsx.log execution marker in stdout, got:\n${execOut}`,
    );

    const probeLua = [
      "local _reported = false",
      "bsx.on('frame', function()",
      "  if _reported or not (game and game.vfx and game.vfx.active) then return end",
      "  local list = game.vfx.active()",
      "  if type(list) == 'table' and #list >= 5 then",
      "    _reported = true",
      "    local parts = {}",
      "    for _, it in ipairs(list) do",
      "      parts[#parts + 1] = string.format('%s(rate=%.2f,loop=%s)', tostring(it.path), tonumber(it.rate) or -1, tostring(it.looping))",
      "    end",
      "    bsx.log('MOCK_VFX_ACTIVE=' .. table.concat(parts, ';'))",
      "  end",
      "end)",
    ].join("\n");
    const probeOut = runMock("MockWorld VFX Raycast Probe", cMockExec, probeLua, "0.25");
    assert.ok(probeOut.includes("MOCK_VFX_FLOW_EXECUTED"), `Missing MOCK_VFX_FLOW_EXECUTED in:\n${probeOut}`);
    assert.ok(probeOut.includes("MOCK_VFX_ACTIVE="), `Missing MOCK_VFX_ACTIVE summary in:\n${probeOut}`);
    assert.ok(
      probeOut.includes("effect/weapon/fire_blade_aura.level.effect(rate=0.75,loop=false)"),
      `Expected vfx_playback-mutated aura handle in:\n${probeOut}`,
    );
    assert.ok(
      probeOut.includes("effect/magic/fireball_loop.level.effect") && probeOut.includes("effect/magic/fireball_hit.action.effect"),
      `Expected raycast_dir travel+impact effects in:\n${probeOut}`,
    );
    assert.ok(
      probeOut.includes("effect/magic/ice_frost_nova.action.effect") && probeOut.includes("effect/magic/lightning_arc.action.effect"),
      `Expected raycast_segment travel+impact effects in:\n${probeOut}`,
    );

    // 6. Verify gather_mult migration -> gather_multiplier, _world_up hot-reload init, finite 0s, UI state conditions (API 8), and MCM slider binding.
    const migrated = schema.parseFlowDocument(JSON.stringify({
      version: 1,
      mod_name: "Flow Audit Fixes",
      mcm_controls: [
        { id: "spd", kind: "slider", label: "Speed", default_num: 1.5, min: 0, max: 5, step: 0.1 },
      ],
      rules: [
        {
          id: "r_mig",
          name: "Legacy Gather Zero Cost",
          enabled: true,
          trigger: { kind: "on_world_ready" },
          conditions: [{ kind: "world_map_open", expected: false }],
          actions: [
            { kind: "set_gameplay", key: "gather_mult", value: 0 },
            { kind: "set_gameplay", key: "move_speed", value: 1.5, mcm_slider_id: "spd" },
            { kind: "set_recipe_tweak", row: 1, material_count_scale: 0 },
          ],
        },
        {
          id: "r_hk",
          name: "Menu Safe Hook",
          enabled: true,
          trigger: { kind: "on_hook", channel: "on_move_speed", mult: 1.2, mult_mcm_id: "spd", add: 0, priority: 0 },
          conditions: [{ kind: "menu_open", expected: false }],
          actions: [],
        },
      ],
    }));
    assert.equal(migrated.error, "");
    const cMig = compileFlow(migrated.doc);
    assert.equal(cMig.lua_api, 8, "UI state conditions must require API 8");
    assert.ok(cMig.lua.includes("local _world_up = (game and game.world_ready and game.world_ready()) == true"));
    assert.ok(cMig.lua.includes("game.tweaks.set_gameplay('gather_multiplier', 0)"));
    assert.ok(cMig.lua.includes("game.tweaks.set_gameplay('move_speed', cfg['spd'])"));
    assert.ok(cMig.lua.includes("material_count_scale = 0.00"));
    assert.ok(cMig.lua.includes("mult = cfg['spd']"));
    assert.ok(cMig.lua.includes("ui_st and ui_st.world_map_open == false"));
    assert.ok(cMig.lua.includes("ui_st and ui_st.menu_open == false"));

    runMock("Flow 2.0 HUD + Macros", cFlow2);

    // 7. Verify API 9 actions + hook channels compile to lua_api=9 and execute in mock-world.
    const api9Flow = {
      version: 1,
      mod_name: "API9 Flow Smoke",
      mcm_controls: [],
      rules: [
        {
          id: "r9_1",
          name: "Apply API9",
          enabled: true,
          trigger: { kind: "on_world_ready" },
          conditions: [],
          actions: [
            { kind: "set_camera_rig", distance_scale: 1.35, yaw_speed: 1.2, pitch_speed: 1.15, camera_shake: false },
            { kind: "set_gamepad_camera", sensitivity_x: 1.6, sensitivity_y: 1.4, inner_deadzone: 0.08, curve: 1.25 },
            { kind: "set_hud_letterbox", enabled: false, scale: 0.5 },
            { kind: "set_hud_element", name: "MiniMapPanel", visible: false },
            { kind: "set_blood", decal_lifetime_scale: 8.0, splatter_scale: 1.5, pool_scale: 1.3, pool_lifetime_scale: 6.0, max_body_decals: 24, droplet_count_scale: 2.0, spray_velocity_scale: 1.4, decal_all_surfaces: true, wetness_duration_scale: 4.0 },
            { kind: "set_destruction", persistent: true, lifetime_scale: 10.0, max_pieces: 250000, fragility: 5, easy_shatter: true, world_gravity_scale: 0.75 },
            { kind: "set_npc_collision", enabled: false },
            { kind: "set_ragdoll_tuning", instant_free_fall: true, motor_stiffness: 0.5, never_freeze: true, unclamp_speed: true, death_launch_scale: 2.0, gravity_factor: 0.6, impulse_scale: 1.25, corpse_lifetime_sec: 120.0, max_dead_bodies: 80 },
            { kind: "trigger_ragdoll", preset: "dynamic", duration_sec: 3.5 },
          ],
        },
        {
          id: "r9_hook",
          name: "API9 Hook",
          enabled: true,
          trigger: { kind: "on_hook", channel: "on_blood_decal_lifetime", mult: 2.0, add: 0, priority: 0 },
          conditions: [],
          actions: [],
        },
      ],
    };
    const cApi9 = compileFlow(api9Flow);
    assert.equal(cApi9.lua_api, 9);
    assert.equal(cApi9.changes, true);
    assert.ok(["camera", "hud", "blood", "physics", "server_commands"].every((u) => cApi9.uses.includes(u)));
    assert.equal(cApi9.warnings.length, 0);
    assert.ok(!schema.HOOK_CHANNEL_LIST.includes("on_minimap_icon_scale"));
    assert.ok(cApi9.lua.includes("pool_lifetime_scale = 6.00"));
    assert.ok(cApi9.lua.includes("max_body_decals = 24"));
    assert.ok(cApi9.lua.includes("droplet_count_scale = 2.00"));
    assert.ok(cApi9.lua.includes("decal_all_surfaces = true"));
    assert.ok(cApi9.lua.includes("fragility = 5"));
    assert.ok(cApi9.lua.includes("world_gravity_scale = 0.75"));
    assert.ok(cApi9.lua.includes("instant_free_fall = true"));
    assert.ok(cApi9.lua.includes("never_freeze = true"));
    assert.ok(cApi9.lua.includes("unclamp_speed = true"));
    assert.ok(cApi9.lua.includes("death_launch_scale = 2.00"));
    assert.ok(cApi9.lua.includes("motor_stiffness = 0.50"));
    assert.ok(cApi9.lua.includes("pcall(game.physics.trigger_ragdoll, 'dynamic', 0, 3.50)"));
    runMock("API 9 Flow Actions", cApi9);
  } else {
    console.warn("Skipping bsx-lua-run.exe execution: binary not found at", runner);
  }

  console.log("PASS test_flow_codegen.mjs");
} finally {
  for (const f of [schemaJs, codegenJs]) {
    if (fs.existsSync(f)) fs.unlinkSync(f);
  }
}
