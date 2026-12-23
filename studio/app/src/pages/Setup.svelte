<script lang="ts">
  import Icon from "../lib/Icon.svelte";
  import StateIcon from "../lib/StateIcon.svelte";
  import { api, pickFolder, type BsxConfigReport } from "../lib/api";
  import { store } from "../lib/store.svelte";
  import { t, tn } from "../lib/i18n.svelte";

  let bsxCfg = $state<BsxConfigReport | null>(null);
  let bsxBusy = $state(false);
  $effect(() => {
    const game = store.game;
    if (!game) { bsxCfg = null; return; }
    api.bsxConfigGet(game).then((r) => { bsxCfg = r; }).catch(() => {});
  });
  async function setBsx(key: string, value: string) {
    if (!store.game || bsxBusy) return;
    bsxBusy = true;
    try {
      bsxCfg = await api.bsxConfigSet(store.game, [[key, value]]);
    } catch (e) {
      store.toast(String(e), "error");
    } finally {
      bsxBusy = false;
    }
  }

  async function chooseGame() {
    const f = await pickFolder(t("Choose the game's bin64 folder (it has CrimsonDesert.exe)"), store.game);
    if (f) await store.useGame(f);
  }
  async function chooseSdk() {
    const f = await pickFolder(t("Choose the unzipped CDAL SDK folder"), store.settings.sdk);
    if (!f) return;
    store.settings.sdk = f;
    await store.saveSettings();
    await store.runDoctor();
  }
  // What each check's button does, when the fix is something Studio can start for you.
  function action(id: string, state: string): { label: string; run: () => void } | null {
    if (state === "ok") return null;
    const bin = store.game;
    switch (id) {
      case "game": case "games": return { label: t("Choose game folder…"), run: chooseGame };
      case "sdk_in_game": return bin ? { label: t("Open bin64"), run: () => api.openFolder(bin) } : null;
      case "sdk": case "catalog": return { label: t("Choose SDK folder…"), run: chooseSdk };
      case "cdal": case "bsx": return { label: t("CDAL releases"), run: () => api.openUrl("https://github.com/cdal-dev/CDAL/releases") };
      case "data": return bin ? { label: t("Open the CDAL folder"), run: () => api.openFolder(bin + "/CDAL") } : null;
      case "python": return { label: "python.org", run: () => api.openUrl("https://www.python.org/downloads/") };
      case "gh": return { label: "cli.github.com", run: () => api.openUrl("https://cli.github.com/") };
      default: return null;
    }
  }
  async function act(a: { run: () => void | Promise<void> }) {
    try { await a.run(); } catch (e) { store.toast(String(e), "error"); }
  }
  let counts = $derived.by(() => {
    const c = store.doctor?.checks ?? [];
    return { fail: c.filter((x) => x.state === "fail").length, warn: c.filter((x) => x.state === "warn").length };
  });
</script>

<div class="page">
  <div class="page-head">
    <h1>{t("Set up")}</h1>
    <p class="lead">{t("Studio looks for Crimson Desert through Steam and checks what a CDAL mod needs to run and to be built. Nothing here changes your game folder. Fixed something outside Studio? Come back to this window and it checks again by itself.")}</p>
  </div>

  <div class="card section">
    <div class="section-title">
      <h2 class="grow">
        {#if store.doctorBusy}{t("Checking…")}
        {:else if counts.fail}{tn("{n} things to fix", counts.fail)}
        {:else if counts.warn}{tn("Ready, with {n} notes", counts.warn)}
        {:else if store.doctor}{t("Everything is in place")}
        {:else}{t("Not checked yet")}{/if}
      </h2>
      <button onclick={chooseGame}><Icon name="folder" size={16} />{t("Game folder…")}</button>
      <button onclick={chooseSdk}><Icon name="folder" size={16} />{t("SDK folder…")}</button>
      <button class="primary" onclick={() => store.runDoctor()} disabled={store.doctorBusy}>
        {#if store.doctorBusy}<span class="spin"></span>{:else}<Icon name="refresh" size={16} />{/if}{t("Check again")}
      </button>
    </div>

    <div class="list">
      {#each store.doctor?.checks ?? [] as c (c.id)}
        <div class="item">
          <StateIcon state={c.state} />
          <div class="grow">
            <div class="row"><strong>{c.title}</strong></div>
            <div class="muted">{c.detail}</div>
            {#if c.fix && c.state !== "ok"}<div class="fix"><Icon name="start" size={14} />{c.fix}</div>{/if}
          </div>
          {#if action(c.id, c.state)}
            {@const a = action(c.id, c.state)!}
            <button class="small" onclick={() => act(a)}>{a.label}</button>
          {/if}
        </div>
      {/each}
    </div>
  </div>

  {#if store.doctor?.installed_asi?.length}
    {@const mods = store.doctor.installed_mods ?? store.doctor.installed_asi.map((file) => ({ file, uses_cdal: false }))}
    <div class="card section">
      <h2>{t(".asi mods in bin64")}</h2>
      <div class="row wrap">
        {#each mods as m}
          <button class="pill mono asi" class:ok={m.uses_cdal} class:plain={!m.uses_cdal}
            title={m.uses_cdal ? t("Uses CDAL. Click to see what it uses.") : t("Doesn't use CDAL. Click to see what it uses and how it could be ported.")}
            onclick={async () => store.game && store.inspect(await api.join(store.game, m.file))}>
            {#if m.uses_cdal}<Icon name="ok" size={12} />{/if}{m.file}
          </button>
        {/each}
      </div>
      <p class="muted">{t("Green ones already go through CDAL. Click any mod to see what it uses: its byte patterns and their CDAL IDs, its hook library, and where its source may be. Mods that hook the same functions without CDAL also show up in the Live log as \"hooked outside CDAL\".")}</p>
    </div>
  {/if}

  {#if store.game && bsxCfg}
    {@const bsxHint: Record<string, string> = {
      "Lua.DevMode": t("Enable Dev Bridge and Console / Inspector connection"),
      "Lua.HotReload": t("Reload edited Lua scripts automatically"),
      "Lua.SnapshotProvider": t("Allow reading player, actor, target, and UI state"),
      "Lua.ServerCommands": t("Allow gameplay, stat, inventory, world, and tweak writes"),
      "Overlay.Enabled": t("Enable F10 in-game BSX Overlay UI"),
      "BSX.UncheckedBuild": t("Allow game events on game builds not yet BSX-checked"),
      "BSX.Delay": t("Startup delay in seconds before loading plugins (0..3600)"),
      "BSX.Keys": t("Enable keyboard hotkey listeners"),
      "BSX.Gamepad": t("Enable gamepad button hotkey listeners (default off)"),
      "BSX.CoSave": t("Enable per-save bsx.save persistence (default off)"),
    }}
    <div class="card section">
      <div class="row">
        <h2 class="grow">{t("BSX settings")}</h2>
        <span class="muted small">{t("INI changes take effect after restarting Crimson Desert.")}</span>
      </div>
      <div class="row wrap">
        {#each bsxCfg.settings as s (s.key)}
          {#if s.kind === "bool"}
            <label class="tick" title={bsxHint[s.key] ?? s.key}>
              <input type="checkbox" checked={s.value === "1"} disabled={bsxBusy}
                onchange={(e) => setBsx(s.key, (e.currentTarget as HTMLInputElement).checked ? "1" : "0")} />
              <span class="mono small">{s.key}</span>
            </label>
          {:else}
            <label class="row" title={bsxHint[s.key] ?? s.key}>
              <span class="mono small">{s.key}</span>
              <input type="number" min="0" max="3600" value={s.value} class="mono bsx-num" disabled={bsxBusy}
                onchange={(e) => setBsx(s.key, (e.currentTarget as HTMLInputElement).value)} />
            </label>
          {/if}
        {/each}
      </div>
    </div>
  {/if}

  <div class="next row">
    <span class="muted grow">{t("Next: port an existing mod or make a new one.")}</span>
    <button onclick={() => (store.page = store.advanced ? "start" : "home")}>{store.advanced ? t("Start") : t("Home")} <Icon name="start" size={16} /></button>
  </div>
</div>

<style>
  .asi { cursor: pointer; }
  .asi:hover { border-color: var(--line-strong, var(--line)); }
  .list { display: grid; }
  .item { display: flex; flex-wrap: wrap; gap: 14px; padding: 12px 2px; border-top: 1px solid var(--line); align-items: flex-start; }
  .item > .grow { min-width: 0; overflow-wrap: anywhere; }
  .item > button { align-self: center; flex: none; }
  .item:first-child { border-top: none; }
  .tick { display: inline-flex; align-items: center; gap: 6px; color: var(--text); cursor: pointer; }
  .bsx-num { width: 74px; text-align: right; flex: none; }
  .fix { margin-top: 6px; display: inline-flex; gap: 6px; align-items: center; font-size: 13px; color: var(--text); background: var(--panel-2); border: 1px solid var(--line); padding: 2px 8px; border-radius: 2px; }
</style>
