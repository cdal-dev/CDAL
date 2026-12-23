<script lang="ts">
  import { onMount } from "svelte";
  import Icon from "./lib/Icon.svelte";
  import { store, DISCORD_INVITE, HUB, REPO_URL, RELEASES_URL, type Page } from "./lib/store.svelte";
  import { api, inTauri, versionCmp } from "./lib/api";
  import { t, tn } from "./lib/i18n.svelte";
  import ScriptReviewModal from "./lib/ScriptReviewModal.svelte";
  import ScriptInstallModal from "./lib/ScriptInstallModal.svelte";
  import BugReportModal from "./lib/BugReportModal.svelte";
  import Player from "./pages/Player.svelte";
  import PlayerStatus from "./pages/PlayerStatus.svelte";
  import PlayerFiles from "./pages/PlayerFiles.svelte";
  import Home from "./pages/Home.svelte";
  import Setup from "./pages/Setup.svelte";
  import Start from "./pages/Start.svelte";
  import MapPage from "./pages/Map.svelte";
  import CheckPage from "./pages/Check.svelte";
  import Ship from "./pages/Ship.svelte";
  import Scripter from "./pages/Scripter.svelte";
  import UiDesigner from "./pages/UiDesigner.svelte";
  import Inspector from "./pages/Inspector.svelte";
  import Ids from "./pages/Ids.svelte";
  import LiveLog from "./pages/LiveLog.svelte";
  import LastRun from "./pages/LastRun.svelte";
  import SettingsPage from "./pages/Settings.svelte";

  type Step = { page: Page; label: string; icon: string; hint: string };
  // Advanced mode: every step and tool. Basic mode (the default): Home and three plain steps.
  // $derived, so the labels follow the language.
  const allSteps: Step[] = $derived([
    { page: "setup", label: t("Set up"), icon: "setup", hint: t("Game, CDAL and tools") },
    { page: "start", label: t("Start"), icon: "start", hint: t("Port a mod or make one") },
    { page: "map", label: t("Map"), icon: "map", hint: t("Addresses to CDAL IDs") },
    { page: "check", label: t("Check"), icon: "check", hint: t("The Done-means list") },
    { page: "ship", label: t("Ship"), icon: "ship", hint: t("Enroll and test") },
  ]);
  const basicSteps: Step[] = $derived([
    { page: "map", label: t("Port"), icon: "map", hint: t("Your mod onto CDAL") },
    { page: "check", label: t("Check"), icon: "check", hint: t("Is the port right?") },
    { page: "ship", label: t("Enroll"), icon: "ship", hint: t("Status after each patch") },
  ]);
  const steps = $derived(store.advanced ? allSteps : basicSteps);
  const tools: { page: Page; label: string; icon: string; shortcut?: string }[] = $derived([
    { page: "scripter", label: t("Lua Scripter"), icon: "code" },
    { page: "uidesigner", label: t("UI Designer"), icon: "layout" },
    { page: "inspector", label: t("Inspector"), icon: "activity" },
    { page: "ids", label: t("ID browser"), icon: "ids", shortcut: "Ctrl+K" },
    { page: "log", label: t("Live log"), icon: "log", shortcut: "Ctrl+L" },
    { page: "lastrun", label: t("Last game run"), icon: "history" },
  ]);
  const visibleTools = $derived(store.advanced ? tools : tools.filter((x) => x.page === "scripter" || x.page === "uidesigner" || x.page === "lastrun"));

  let setupState = $derived.by(() => {
    const c = store.doctor?.checks ?? [];
    if (c.some((x) => x.state === "fail")) return "fail";
    if (c.some((x) => x.state === "warn")) return "warn";
    return c.length ? "ok" : "";
  });

  // One line of status under each step, and whether the step is done (a green check in its cell).
  const stepStatus = $derived.by((): Record<string, { line?: string; done: boolean }> => {
    const c = store.doctor?.checks ?? [];
    const fails = c.filter((x) => x.state === "fail").length;
    const warns = c.filter((x) => x.state === "warn").length;
    const items = store.check?.items ?? [];
    const toFix = items.filter((x) => x.state === "fail").length;
    const toLook = items.filter((x) => x.state === "warn").length;
    const f = store.scan?.findings ?? [];
    const pats = f.filter((x) => x.kind === "pattern");
    return {
      setup: c.length
        ? { line: fails ? tn("{n} things to fix", fails) : warns ? tn("{n} things to look at", warns) : t("Ready"), done: !fails }
        : { done: false },
      start: store.project ? { line: store.modName || t("Mod open"), done: true } : { done: false },
      map: store.scan
        ? { line: store.advanced ? tn("{n} patterns, {ids} with an ID", pats.length, { ids: pats.filter((x) => x.id).length }) : store.modName || t("Scanned"), done: true }
        : { done: false },
      check: items.length
        ? { line: toFix ? t("{n} to fix before you publish", { n: toFix }) : toLook ? t("{n} to look at", { n: toLook }) : t("All done"), done: !toFix && !toLook }
        : { done: false },
      ship: { done: false },
    };
  });

  // Drop a mod's folder anywhere on the window to open it (Map scans it straight away).
  let dragging = $state(false);
  onMount(() => {
    if (!inTauri) return;
    void store.init();
    let unlisten: (() => void) | undefined;
    let unlistenClose: (() => void) | undefined;
    import("@tauri-apps/api/event").then(async ({ listen }) => {
      unlistenClose = await listen("still-changing-game", () => store.toast(t("Companion is still installing or removing CDAL. Wait until that is done."), "error"));
    }).catch(() => {});
    import("@tauri-apps/api/webview").then(async ({ getCurrentWebview }) => {
      unlisten = await getCurrentWebview().onDragDropEvent(async (e) => {
        const p = e.payload;
        if (p.type === "enter" || p.type === "over") dragging = true;
        else if (p.type === "leave") dragging = false;
        else if (p.type === "drop") {
          dragging = false;
          if (!store.ready) return;
          if (store.playerView) {
            await store.openScriptDrop(p.paths);
            return;
          }
          const first = p.paths[0];
          if (!first) return;
          const kind = await api.pathKind(first).catch(() => "none");
          if (kind === "dir") await store.port(first);
          else if (/\.(asi|dll)$/i.test(first)) await store.inspect(first);
          else store.toast(t("Drop the folder with the mod's source, or a built mod's .asi file."), "error");
        }
      });
    }).catch(() => {});
    return () => { unlisten?.(); unlistenClose?.(); };
  });

  // Ctrl+1 to Ctrl+5 (Ctrl+3 in basic mode): the steps. Ctrl+K: search the IDs. Ctrl+L: the Live log.
  // Ctrl+- / Ctrl+= / Ctrl+0: UI zoom.
  function keys(e: KeyboardEvent) {
    if (!store.ready) return;
    if (!(e.ctrlKey || e.metaKey) || e.altKey) return;
    if (e.key === "-" || e.key === "_") {
      e.preventDefault();
      void store.setUiScale(store.uiScale - 5);
      return;
    }
    if (e.key === "=" || e.key === "+") {
      e.preventDefault();
      void store.setUiScale(store.uiScale + 5);
      return;
    }
    if (e.key === "0") {
      e.preventDefault();
      void store.setUiScale(100);
      return;
    }
    if (e.shiftKey || store.playerView || (store.page === "uidesigner" && store.designerWorkspace)) return;
    const n = Number(e.key);
    if (n >= 1 && n <= steps.length) store.page = steps[n - 1].page;
    else if (store.advanced && (e.key === "k" || e.key === "K")) store.page = "ids";
    else if (store.advanced && (e.key === "l" || e.key === "L")) store.page = "log";
    else return;
    e.preventDefault();
  }
  const companionUpdate = $derived.by(() => {
    const cur = store.player?.app_version;
    const newest = store.player?.online?.newest;
    if (!cur || !newest) return null;
    const cmp = versionCmp(cur, newest);
    return cmp !== null && cmp < 0 ? newest : null;
  });
</script>

<svelte:window onkeydown={keys} onfocus={() => inTauri && store.catalog && store.refreshOnReturn()} />

{#if dragging}
  {#if store.playerView}
    <div class="drop"><div class="dropbox"><Icon name="plus" size={28} /><strong>{t("Drop a BSX Lua script (.zip or folder)")}</strong><span class="muted">{t("Checks script.json first and asks before installing into bin64\\BSX\\scripts.")}</span></div></div>
  {:else}
    <div class="drop"><div class="dropbox"><Icon name="folder" size={28} /><strong>{t("Drop the mod's source folder, or a built .asi")}</strong><span class="muted">{t("A folder opens on {tab}; an .asi shows what it uses. Nothing in either changes.", { tab: store.advanced ? t("Map") : t("Port") })}</span></div></div>
  {/if}
{/if}

{#if !store.ready && inTauri}
  <!-- Nothing yet: the saved settings are being read, which takes a moment. -->
{:else if store.playerView}
<div class="player-shell">
  <header class="topbar">
    <nav class="top-nav" aria-label={t("Main navigation")}>
      <button class="top-tab" class:active={store.page === "player"} onclick={() => (store.page = "player")}>{t("Home")}</button>
      <button class="top-tab" class:active={store.page === "player-status"} onclick={() => (store.page = "player-status")}>{t("Status")}</button>
      <button class="top-tab" class:active={store.page === "player-files"} onclick={() => (store.page = "player-files")}>{t("Files")}</button>
      <button class="top-tab" class:active={store.page === "lastrun"} onclick={() => (store.page = "lastrun")}>{t("Help")}</button>
      <button class="top-tab" class:active={store.page === "settings"} onclick={() => (store.page = "settings")}>{t("Settings")}</button>
    </nav>
    <div class="grow"></div>
    {#if store.player?.local}
      <span class="pill {store.player.local.game_build ? 'ok' : 'warn'}" title={store.player.local.bin64}>
        {t("Game {build}", { build: store.player.local.game_build ?? t("build unknown to CDAL") })}
      </span>
    {/if}
    <button class="author-btn" onclick={() => store.setPlayerView(false)} disabled={!!store.playerBusy}
      title={t("Port, check and enroll a mod, and edit Lua scripts")}>
      <Icon name="code" size={15} /> {t("Mod author tools")}
    </button>
  </header>

  {#if store.fatal}
    <div class="fatal"><strong>{t("Something went wrong.")}</strong> {store.fatal} {t("Reinstall Companion, or open Report a bug from Settings.")}</div>
  {/if}
  <section class="content">
    {#if !inTauri}
      <div class="empty">{t("CDAL Studio runs as a desktop app. Start it with")} <code>npm run tauri dev</code>.</div>
    {:else if store.page === "player"}<Player />
    {:else if store.page === "player-status"}<PlayerStatus />
    {:else if store.page === "player-files"}<PlayerFiles />
    {:else if store.page === "lastrun"}<LastRun />
    {:else if store.page === "settings"}<SettingsPage />
    {:else}<Player />
    {/if}
  </section>

  <footer class="footbar">
    <div class="foot-left">
      {#if store.player?.app_version}<span class="mono muted">v{store.player.app_version}</span>{/if}
      <span class="muted">{t("Free, unofficial community project. Not affiliated with Pearl Abyss.")}</span>
      {#if companionUpdate}
        <button class="link update-note" onclick={() => store.openExternal(RELEASES_URL)}>
          {t("New Companion release ({ver})", { ver: companionUpdate })}
        </button>
      {/if}
    </div>
    <div class="foot-links">
      <button class="link" onclick={() => store.openExternal(HUB)}>{t("Mod status website")}</button>
      <button class="link" onclick={() => store.openExternal(REPO_URL)}>GitHub</button>
      <button class="link" onclick={() => store.openExternal(DISCORD_INVITE)}>Discord</button>
    </div>
  </footer>
</div>
<ScriptReviewModal />
<ScriptInstallModal />
{:else}
<div class="shell" class:workspace={store.page==="uidesigner" && store.designerWorkspace}>
  <nav>
    <div class="brand">
      <div class="name">{t("Mod author tools")}</div>
      <div class="sub">{store.catalog ? `${t("{n} IDs", { n: store.catalog.count })} · ${store.catalog.latest ?? ""}` : t("loading…")}</div>
    </div>

    <button class="nav tool" class:active={store.page === "home"} onclick={() => (store.page = "home")}>
      <Icon name="home" /> <span class="label">{t("Home")}</span>
    </button>

    <div class="group">{t("Your mod")}</div>
    {#each steps as s, i}
      {@const st = stepStatus[s.page]}
      {@const current = store.page === s.page}
      <button class="nav" class:active={current} onclick={() => (store.page = s.page)} title="{s.label} (Ctrl+{i + 1})">
        <span class="cell" class:current class:done={!current && st?.done} aria-label={current ? t("current step") : st?.done ? t("done") : t("step {n}", { n: i + 1 })}>
          {#if !current && st?.done}<Icon name="ok" size={12} stroke={2.4} />{:else}{i + 1}{/if}
        </span>
        <span class="grow">
          <span class="label">{s.label}</span>
          <span class="hint" title={st?.line ?? s.hint}>{st?.line ?? s.hint}</span>
        </span>
      </button>
    {/each}

    {#if visibleTools.length}
      <div class="group">{t("Tools")}</div>
      {#each visibleTools as tool}
        <button class="nav tool" class:active={store.page === tool.page} onclick={() => (store.page = tool.page)} title={tool.shortcut ? `${tool.label} (${tool.shortcut})` : tool.label}>
          <Icon name={tool.icon} /> <span class="label">{tool.label}</span>
        </button>
      {/each}
    {/if}

    <div class="spacer"></div>
    <button class="nav tool player-switch" onclick={() => store.setPlayerView(true)} disabled={!!store.playerBusy}
      title={t("Install, update and check CDAL in your game")}>
      <Icon name="play" size={16} /> <span class="label">{t("Player view")}</span>
    </button>
    <label class="mode" title={t("Advanced mode shows every step, the ID browser, the Live log and the full scan details")}>
      <input type="checkbox" checked={store.advanced} onchange={(e) => store.setAdvanced((e.currentTarget as HTMLInputElement).checked)} />
      {t("Advanced mode")}
    </label>
    <button class="nav tool" class:active={store.page === "settings"} onclick={() => (store.page = "settings")}>
      <Icon name="settings" /> <span class="label">{t("Settings")}</span>
    </button>
  </nav>

  <main>
    <header>
      <div class="crumb grow">
        {#if store.project}
          <Icon name="folder" size={16} />
          <span class="proj" title={store.project}>{store.modName || store.project}</span>
          <span class="path">{store.project}</span>
        {:else}
          <span class="faint">{t("No mod open. Choose one on")} <button class="link" onclick={() => (store.page = store.advanced ? "start" : "home")}>{store.advanced ? t("Start") : t("Home")}</button>.</span>
        {/if}
      </div>
      {#if store.doctor?.game}
        <span class="pill {store.doctor.game.build ? 'ok' : 'warn'}" title={t("Game at {folder}. The newest build this Studio knows: {latest}.", { folder: store.doctor.game.bin64, latest: store.catalog?.latest ?? "?" })}>
          {t("Game {build}", { build: store.doctor.game.build ?? t("build unknown to CDAL") })}
        </span>
      {/if}
      <button
        class="launch-btn"
        title={t("Launch Crimson Desert via Steam")}
        onclick={() => store.launchGame()}
      >
        <Icon name="play" size={13} /> {t("Launch Game")}
      </button>
    </header>

    {#if store.fatal}
      <div class="fatal"><strong>{t("Something went wrong.")}</strong> {store.fatal} {t("Reinstall Studio, or send the report from Settings, Studio log.")}</div>
    {/if}
    <section class="content">
      {#if !inTauri}
        <div class="empty">{t("CDAL Studio runs as a desktop app. Start it with")} <code>npm run tauri dev</code>.</div>
      {:else if store.page === "home"}<Home />
      {:else if store.page === "setup"}<Setup />
      {:else if store.page === "start"}<Start />
      {:else if store.page === "scripter"}<Scripter />
      {:else if store.page === "uidesigner"}<UiDesigner />
      {:else if store.page === "inspector"}<Inspector />
      {:else if store.page === "map"}<MapPage />
      {:else if store.page === "check"}<CheckPage />
      {:else if store.page === "ship"}<Ship />
      {:else if store.page === "ids"}<Ids />
      {:else if store.page === "log"}<LiveLog />
      {:else if store.page === "lastrun"}<LastRun />
      {:else if store.page === "settings"}<SettingsPage />
      {/if}
    </section>
  </main>
</div>
{/if}

<BugReportModal />

<div class="toasts" role="status" aria-live="polite">
  {#each store.toasts as toast (toast.id)}
    <div class="toast {toast.kind}">
      <Icon name={toast.kind === "ok" ? "ok" : "warn"} size={16} /><span class="grow">{toast.text}</span>
      <button class="x" aria-label={t("Close")} onclick={() => store.dismiss(toast.id)}><Icon name="x" size={13} /></button>
    </div>
  {/each}
</div>

<style>
  .player-shell { display: flex; flex-direction: column; height: 100%; background: var(--bg); }
  .topbar {
    display: flex; align-items: center; gap: 16px; padding: 0 20px; min-height: 46px;
    background: var(--side); border-bottom: 1px solid var(--line); flex-wrap: wrap;
  }
  .top-nav { display: flex; align-items: stretch; gap: 4px; align-self: stretch; background: transparent; border: none; padding: 0; overflow: visible; flex-direction: row; }
  .top-tab {
    all: unset; position: relative; cursor: pointer; padding: 0 12px; display: inline-flex; align-items: center;
    font-size: 13.5px; font-weight: 500; color: var(--muted); white-space: nowrap;
  }
  .top-tab:hover { color: var(--text); }
  .top-tab.active { color: var(--text); font-weight: 600; }
  .top-tab.active::after { content: ""; position: absolute; left: 8px; right: 8px; bottom: 0; height: 2px; background: var(--accent); }
  .top-tab:focus-visible { outline: 1px solid var(--text); outline-offset: -2px; }
  .author-btn {
    padding: 5px 12px; min-height: 30px; font-size: 13px; font-weight: 500;
    background: var(--surface); border-color: var(--line2); color: var(--text);
  }
  .author-btn:hover { background: var(--sel); border-color: var(--muted); }
  .author-btn :global(svg) { color: var(--accent); }
  .footbar {
    display: flex; align-items: center; justify-content: space-between; flex-wrap: wrap; gap: 10px;
    padding: 8px 20px; border-top: 1px solid var(--line); background: var(--side); font-size: 12px;
  }
  .foot-left { display: flex; align-items: center; gap: 12px; flex-wrap: wrap; }
  .update-note { color: var(--warn); font-weight: 500; }
  .foot-links { display: flex; align-items: center; gap: 16px; }
  .shell.workspace { grid-template-columns:minmax(0,1fr); }
  .shell.workspace > nav, .shell.workspace > main > header { display:none; }
  .shell { display: grid; grid-template-columns: 232px minmax(0, 1fr); height: 100%; }
  @media (max-width: 1080px) { .shell { grid-template-columns: 196px minmax(0, 1fr); } }
  nav { background: var(--side); border-right: 1px solid var(--line); padding: 14px 8px 10px; display: flex; flex-direction: column; gap: 1px; overflow: auto; }
  .brand { display: grid; gap: 2px; padding: 2px 8px 10px; }
  .name { font-size: 13.5px; font-weight: 600; letter-spacing: -0.01em; }
  .sub { font-size: 11.5px; color: var(--muted); font-family: var(--mono); }
  .group { font-size: 11px; text-transform: uppercase; letter-spacing: .07em; color: var(--muted); font-weight: 600; padding: 14px 8px 6px; }
  .nav { all: unset; position: relative; display: flex; align-items: center; gap: 10px; padding: 6px 8px; border-radius: var(--radius); cursor: pointer; color: var(--text); }
  .nav :global(svg) { color: var(--muted); flex: none; }
  .nav:disabled { opacity: .5; cursor: default; }
  .nav:hover { background: var(--surface); }
  .nav.active { background: var(--sel); }
  .nav.active::before { content: ""; position: absolute; left: -8px; top: 5px; bottom: 5px; width: 2px; background: var(--accent); }
  .nav:focus-visible { outline: 1px solid var(--text); outline-offset: -1px; }
  .cell { width: 20px; height: 20px; border-radius: var(--radius-sm); border: 1px solid var(--line2); display: grid; place-items: center; font: 500 10.5px var(--mono); color: var(--muted); flex: none; }
  .cell.done, .cell.done :global(svg) { color: var(--ok); }
  .cell.current { background: var(--accent); border-color: var(--accent); color: var(--on-accent); }
  .label { display: block; color: inherit; }
  .hint { display: -webkit-box; -webkit-box-orient: vertical; -webkit-line-clamp: 2; line-clamp: 2; font-size: 12px; color: var(--muted); line-height: 1.3; overflow: hidden; overflow-wrap: anywhere; }
  .spacer { flex: 1; }
  .player-switch { background: var(--surface); border: 1px solid var(--line2); font-weight: 500; margin-bottom: 4px; }
  .player-switch:hover { background: var(--sel); border-color: var(--muted); }
  .player-switch :global(svg) { color: var(--accent); }
  .mode { display: flex; align-items: center; gap: 8px; padding: 6px 8px; font-size: 12.5px; color: var(--muted); cursor: pointer; }
  .mode input { width: auto; margin: 0; }
  main { display: flex; flex-direction: column; min-width: 0; min-height: 0; }
  header { display: flex; align-items: center; flex-wrap: wrap; gap: 10px; padding: 6px 16px; border-bottom: 1px solid var(--line); background: var(--bg); min-height: 44px; }
  .crumb { display: flex; align-items: center; gap: 10px; min-width: 0; }
  .crumb :global(svg) { color: var(--muted); flex: none; }
  .proj { font-weight: 600; white-space: nowrap; overflow: hidden; text-overflow: ellipsis; max-width: 240px; flex-shrink: 1; }
  .path { font: 11.5px var(--mono); color: var(--muted); white-space: nowrap; overflow: hidden; text-overflow: ellipsis; flex: 1; min-width: 0; }
  .launch-btn { display: inline-flex; align-items: center; gap: 5px; padding: 4px 10px; font-size: 12px; border-radius: var(--radius-sm); white-space: nowrap; }
  .content { overflow: auto; min-height: 0; flex: 1; }
  .fatal { color: var(--text); border-left: 2px solid var(--fail); padding: 8px 20px; border-bottom: 1px solid var(--line); }
  .toasts { position: fixed; right: 18px; bottom: 18px; display: grid; gap: 8px; z-index: 50; max-width: calc(100vw - 36px); }
  .toast { display: flex; gap: 8px; align-items: center; background: var(--side); border: 1px solid var(--line2); border-radius: var(--radius); padding: 8px 12px; max-width: 460px; }
  .toast.ok :global(svg:first-child) { color: var(--ok); } .toast.error :global(svg:first-child) { color: var(--fail); }
  .toast > span { min-width: 0; overflow-wrap: anywhere; }
  .toast .x { all: unset; cursor: pointer; color: var(--muted); padding: 2px; border-radius: var(--radius-sm); display: inline-grid; }
  .toast .x:hover { color: var(--text); background: var(--surface); }
  .drop { position: fixed; inset: 0; z-index: 100; background: color-mix(in srgb, var(--bg) 70%, transparent); display: grid; place-items: center; pointer-events: none; }
  .dropbox { display: grid; justify-items: center; gap: 6px; padding: 28px 40px; border: 1px dashed var(--line2); border-radius: var(--radius); background: var(--bg); color: var(--muted); }
  .dropbox strong { color: var(--text); font-size: 14px; }
</style>
