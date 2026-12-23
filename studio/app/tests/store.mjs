// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
// Which game folder Companion works on, with a pretend backend: right after the start, and while the player
// switches folders. No WebView and no game files. The last test reads the pages themselves.
import test, { after, beforeEach } from "node:test";
import assert from "node:assert/strict";
import { readFile, readdir } from "node:fs/promises";
import { createServer } from "vite";
import { svelte } from "@sveltejs/vite-plugin-svelte";

const STEAM = "C:\\Steam\\Crimson Desert\\bin64", MINE = "D:\\Games\\Crimson Desert\\bin64", OTHER = "E:\\Test\\bin64";
const src = new URL("../src/", import.meta.url);

let saved, calls, answer;
const local = (game) => ({ local: { bin64: game ?? STEAM }, games: [], next: "ready" });
globalThis.window = {
  __TAURI_INTERNALS__: {
    transformCallback: () => 1, unregisterCallback() {},
    invoke: async (cmd, args) => {
      calls.push([cmd, args]);
      return answer[cmd]?.(args) ?? null;
    },
  },
};
const server = await createServer({
  configFile: false, appType: "custom", logLevel: "error", plugins: [svelte({ configFile: false })],
  server: { middlewareMode: true, hmr: false, ws: false, watch: null }, optimizeDeps: { noDiscovery: true },
});
after(() => server.close());
globalThis.document = { documentElement: { dataset: {}, style: { setProperty() {} } } };

const later = () => { let done; const wait = new Promise((r) => (done = r)); return { wait, done }; };
const tick = () => new Promise((r) => setTimeout(r, 5));
const asked = (cmd) => calls.filter(([c]) => c === cmd).map(([, a]) => a.game);
let store;
beforeEach(async () => {
  calls = [];
  saved = { author: "", recent: [], view: "player", language: "en", game: MINE, ids_checked: Math.floor(Date.now() / 1000) };
  answer = {
    settings_get: () => ({ ...saved }), settings_set: (a) => { saved = a.settings; },
    player_status: (a) => local(a.game), run_doctor: (a) => ({ game: { bin64: a.game ?? STEAM }, checks: [] }),
    catalog_info: () => ({ count: 1, latest: "1.0.0.4090" }), bsx_designer_launch: () => false,
    player_run: () => ({ code: 0, status: "done", reason: "", message: "", changed: [], kept: [], data_pending: "" }),
  };
  server.moduleGraph.invalidateAll();
  ({ store } = await server.ssrLoadModule("/src/lib/store.svelte.ts"));
});

test("pages wait for the saved settings, and the first question is about the chosen folder", async () => {
  const settings = later();
  answer.settings_get = () => settings.wait;
  const init = store.init();
  await tick();
  assert.equal(store.ready, false);
  assert.deepEqual(asked("player_status"), []);
  settings.done({ ...saved });
  await init;
  assert.equal(store.ready, true);
  assert.deepEqual(asked("player_status"), [MINE]);
  assert.equal(store.game, MINE);
});

test("the pages show even when the settings can't be read", async () => {
  answer.settings_get = () => { throw new Error("damaged"); };
  await store.init();
  assert.equal(store.ready, true);
  assert.equal(store.game, STEAM);
});

test("a switch of folder leaves nothing of the old one, not even a late answer", async () => {
  await store.init();
  const old = later();
  answer.player_status = (a) => (a.game === MINE ? old.wait : local(a.game));
  const slow = store.refreshPlayer();
  await tick();
  const move = store.useGame(OTHER);
  assert.equal(store.game, OTHER);
  assert.equal(await store.runPlayer({ kind: "repair", bsx: false }), null);
  old.done(local(MINE));
  await Promise.all([slow, move]);
  assert.equal(store.player.local.bin64, OTHER);
  assert.equal(saved.game, OTHER);
  await store.runPlayer({ kind: "repair", bsx: false });
  assert.deepEqual(asked("player_run"), [OTHER]);
});

test("the author tools follow a switch while Set up still checks the old folder", async () => {
  saved.view = "author";
  await store.init();
  const old = later();
  answer.run_doctor = (a) => (a.game === MINE ? old.wait : { game: { bin64: a.game ?? STEAM }, checks: [] });
  const slow = store.runDoctor();
  await tick();
  const move = store.useGame(null);
  old.done({ game: { bin64: MINE }, checks: [] });
  await Promise.all([slow, move]);
  assert.equal(store.doctor.game.bin64, STEAM);
  assert.equal(store.game, STEAM);
});

test("App shows no page before the settings are read, and only useGame changes the folder", async () => {
  const app = await readFile(new URL("App.svelte", src), "utf8");
  assert.match(app, /\{#if !store\.ready && inTauri\}/);
  for (const dir of ["pages/", "lib/"]) {
    for (const name of await readdir(new URL(dir, src))) {
      if (!/\.(svelte|ts)$/.test(name) || name === "store.svelte.ts") continue;
      const text = await readFile(new URL(dir + name, src), "utf8");
      assert.doesNotMatch(text, /settings\.game\s*=[^=]|settings\[key\]\s*=/, `${name} must use store.useGame`);
    }
  }
});
