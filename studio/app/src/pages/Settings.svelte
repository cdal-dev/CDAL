<script lang="ts">
  import { onMount, tick } from "svelte";
  import Icon from "../lib/Icon.svelte";
  import CopyButton from "../lib/CopyButton.svelte";
  import { highlightLog } from "../lib/highlight";
  import { api, pickFolder } from "../lib/api";
  import { store } from "../lib/store.svelte";
  import { LANGUAGES, LANGUAGE_NAMES, setLanguage, systemLanguage, t, tn } from "../lib/i18n.svelte";

  let log = $state<{ path: string; lines: string[]; errors: number } | null>(null);
  let logEl = $state<HTMLPreElement | null>(null);
  let removing = $state(false);
  let deleteMine = $state(false);
  let onlyBsx = $state(false);

  const playerLocal = $derived(store.player?.local ?? null);
  const playerBlocked = $derived(!!store.playerBusy || !!playerLocal?.game_running);
  const detectedGame = $derived(playerLocal?.bin64 ?? store.doctor?.game?.bin64 ?? null);
  const selectedLanguage = $derived(
    store.settings.language && LANGUAGES.includes(store.settings.language) ? store.settings.language : "",
  );

  // CDAL's data for a chosen game version. "" is the installed one, or the newest when there is none for it.
  let chosenVersion = $state("");
  const installedVersion = $derived(playerLocal?.game_build ?? "");
  const versions = $derived(store.player?.online?.versions ?? []);
  const dataVersion = $derived(chosenVersion || (versions.some((v) => v.build === installedVersion) ? installedVersion : versions[0]?.build ?? ""));
  const haveData = $derived(playerLocal?.data_builds ?? []);
  function versionLabel(v: { build: string; game_version: string }): string {
    const name = v.game_version ? `${v.game_version} (${v.build})` : v.build;
    const notes = [v.build === installedVersion ? t("your game") : "", haveData.includes(v.build) ? t("data installed") : ""].filter(Boolean);
    return notes.length ? `${name} - ${notes.join(", ")}` : name;
  }

  let mcpCommand = $state("cdal-studio");
  onMount(() => {
    void api.bsxDesignerCli().then(path=>{if(path)mcpCommand=path;}).catch(()=>{});
    if (store.playerView && !store.player) void store.refreshPlayer();
  });

  async function uninstallFromSettings() {
    const bsx_only = onlyBsx && !!playerLocal?.bsx;
    const done = bsx_only ? t("BSX and Lua are removed. CDAL is still there.")
      : deleteMine ? t("CDAL and BSX are removed.") : t("CDAL and BSX are removed. Your scripts and settings are still there.");
    if (await store.runPlayerAction({ kind: "uninstall", bsx_only, delete_user_files: deleteMine }, done)) {
      removing = false;
      deleteMine = false;
      onlyBsx = false;
    }
  }
  const mcpConfig = $derived.by(() => {
    const args = ["mcp"];
    if (store.settings.sdk) args.push("--sdk", store.settings.sdk);
    if (store.game) args.push("--game", store.game);
    return JSON.stringify(
      { mcpServers: { "cdal-studio": { command: mcpCommand, args } } },
      null,
      2,
    );
  });

  async function refreshLog() {
    try {
      log = await api.logTail(150);
      await tick();
      if (logEl) logEl.scrollTop = logEl.scrollHeight;
    } catch (e) {
      store.toast(String(e), "error");
    }
  }
  async function clearLog() {
    try {
      await api.logClear();
      await refreshLog();
      store.toast(t("Log cleared."));
    } catch (e) {
      store.toast(String(e), "error");
    }
  }
  void refreshLog();

  async function setPath(key: "game" | "sdk", title: string) {
    const f = await pickFolder(title, store.settings[key]);
    if (!f) return;
    store.settings[key] = f;
    await store.saveSettings();
    if (!store.playerView) await store.runDoctor();
    if (key === "game") await store.refreshPlayer();
  }
  async function loadCatalog() {
    const f = await pickFolder(t("Choose a CDAL repository or SDK folder (it has docs/reference/ids.json)"));
    if (!f) return;
    try {
      store.catalog = await api.catalogLoad(f);
      store.settings.catalog = f;
      await store.saveSettings();
      store.toast(t("Catalog loaded: {n} IDs, newest build {build}", { n: store.catalog.count, build: store.catalog.latest ?? "" }));
    } catch (e) { store.toast(String(e), "error"); }
  }
  let updatingIds = $state(false);
  async function updateIds() {
    updatingIds = true;
    try { await store.updateIds(); } finally { updatingIds = false; }
  }
  async function builtIn() {
    store.catalog = await api.catalogLoad(null);
    store.settings.catalog = null;
    await store.saveSettings();
    store.toast(t("Using the catalog built into Studio"));
  }
  // "" follows the system language.
  async function chooseLanguage(code: string) {
    store.settings.language = code || null;
    setLanguage(store.settings.language);
    await store.saveSettings();
    // Set-up checks and Check come from the core, in the language it had when they ran: run both again
    // (Check runs when its page is next shown).
    store.checkFor = null;
    if (!store.playerView) await store.runDoctor();
    if (store.playerView) await store.refreshPlayer();
  }
</script>

{#snippet foldersCard()}
  <div class="card section">
    <h2>{t("Folders")}</h2>
    <div class="kv"><span class="muted">{t("Game (bin64)")}</span><span class="mono grow">{store.settings.game ?? (detectedGame ? t("found through Steam: {folder}", { folder: detectedGame }) : t("found through Steam"))}</span>
      <button class="small" onclick={() => setPath("game", t("Choose the game's bin64 folder"))}>{t("Change…")}</button>
      {#if store.settings.game}<button class="small ghost" onclick={async () => { store.settings.game = null; await store.saveSettings(); if (!store.playerView) await store.runDoctor(); await store.refreshPlayer(); }}>{t("Use Steam")}</button>{/if}</div>
    {#if !store.playerView}
    <div class="kv"><span class="muted">{t("CDAL SDK")}</span><span class="mono grow">{store.settings.sdk ?? t("not chosen")}</span>
      <button class="small" onclick={() => setPath("sdk", t("Choose the unzipped CDAL SDK folder"))}>{t("Change…")}</button></div>
    <label>{t("Your name or handle (new projects and enrollments)")}<input bind:value={store.settings.author} onchange={() => store.saveSettings()} /></label>
    {/if}
  </div>
{/snippet}

{#snippet languageCard()}
  <div class="card section">
    <h2>{t("Language")}</h2>
    <select value={selectedLanguage} onchange={(e) => chooseLanguage((e.currentTarget as HTMLSelectElement).value)} style="max-width:320px">
      <option value="">{t("Like Windows ({language})", { language: LANGUAGE_NAMES[systemLanguage()] ?? systemLanguage() })}</option>
      {#each LANGUAGES as code}<option value={code}>{LANGUAGE_NAMES[code] ?? code}</option>{/each}
    </select>
    <p class="muted">
      {#if store.playerView}
        {t("Companion's screens are translated automatically; English is the reference. Report a mistake in #porting-help on the CDAL Discord.")}
      {:else}
        {t("Studio's screens are translated automatically; English is the reference. Report a mistake in #porting-help on the CDAL Discord. Files Studio writes into your mod stay in English.")}
      {/if}
    </p>
  </div>
{/snippet}

{#snippet appearanceCard()}
  <div class="card section">
    <h2>{t("Appearance")}</h2>
    <div class="seg">
      {#each [["", t("Like Windows")], ["light", t("Light")], ["dark", t("Dark")]] as [v, l]}
        <button class:on={(store.settings.theme ?? "") === v} onclick={async () => { store.settings.theme = v || null; store.applyTheme(); await store.saveSettings(); }}>{l}</button>
      {/each}
    </div>
    <div class="kv">
      <span class="muted">{t("App size")}</span>
      <div class="seg">
        {#each [75, 85, 90, 100, 110, 125] as pct}
          <button class:on={store.uiScale === pct} onclick={() => store.setUiScale(pct)}>{pct}%</button>
        {/each}
      </div>
    </div>
    <div class="kv">
      <span class="muted">{store.playerView ? t("Code and log font size") : t("Script font size")}</span>
      <div class="row">
        <button class="small" disabled={store.editorFontSize <= 9} onclick={() => store.setEditorFontSize(store.editorFontSize - 1)}>-</button>
        <span class="mono" style="min-width:42px;text-align:center">{store.editorFontSize}px</span>
        <button class="small" disabled={store.editorFontSize >= 22} onclick={() => store.setEditorFontSize(store.editorFontSize + 1)}>+</button>
      </div>
    </div>
  </div>
{/snippet}

{#snippet logCard()}
  <div class="card section">
    <div class="section-title">
      <h2 class="grow">{store.playerView ? t("App log") : t("Studio log")} {#if log?.errors}<span class="pill fail">{tn("{n} errors recently", log.errors)}</span>{/if}</h2>
      {#if log?.lines.length}
        <CopyButton text={log.lines.join("\n")} label={t("Copy")} small={true} />
      {/if}
      <button class="small" disabled={!log?.lines.length} onclick={clearLog}><Icon name="trash" size={14} />{t("Clear")}</button>
      <button class="small" onclick={refreshLog}><Icon name="refresh" size={14} />{t("Refresh")}</button>
      <button class="small" onclick={() => log && api.openFolder(log.path)}><Icon name="folder" size={14} />{t("Open folder")}</button>
    </div>
    <p class="muted">
      {store.playerView ? t("Everything Companion did and every error, with the reason.") : t("Everything Studio did and every error, with the reason.")}
      <span class="mono">{log?.path}</span>
    </p>
    <pre bind:this={logEl} class="log" style="font-size:{store.editorFontSize}px">{#if log?.lines.length}{@html highlightLog(log.lines.join("\n"))}{:else}{t("Empty.")}{/if}</pre>
    <div class="row wrap">
      <button class="primary" onclick={() => (store.bugReportModal = true)}>
        <Icon name="external" size={14} />{t("Report a bug")}
      </button>
      <span class="muted small">{t("Opens a pre-filled bug report on GitHub with your versions and redacted logs, or lets you copy it for Discord.")}</span>
    </div>
  </div>
{/snippet}

<div class={store.playerView ? "page player-settings" : "page settings-page"}>
  <div class="page-head">
    <h1>{t("Settings")}</h1>
    {#if store.playerView}<p class="lead">{t("You can leave all of this alone unless you want to change something.")}</p>{/if}
  </div>

  {#if store.playerView}
    <div class="settings-grid">
      <div class="col">
        {#if playerLocal?.cdal_installed}
          <div class="card section opts-card">
            <h2>{t("CDAL and BSX")}</h2>
            <div class="opt-row">
              <div class="grow">
                <div class="opt-title">{t("Keep CDAL working after game updates")}</div>
                <div class="muted small">{t("Windows gets CDAL's new addresses by itself, never while you play. When a new version of CDAL itself is out, click Update on Home.")}</div>
              </div>
              <button class="switch" role="switch" aria-checked={playerLocal.auto_update} disabled={!!store.playerBusy}
                aria-label={t("Keep CDAL working after game updates")}
                onclick={() => { const on = !playerLocal.auto_update; void store.runPlayerAction({ kind: "auto-update", on, no_window: false, hours: 2 }, on ? t("Automatic address updates are on.") : t("Automatic address updates are off.")); }}></button>
            </div>
            {#if playerLocal.auto_update}
              <div class="opt-row">
                <div class="grow">
                  <div class="opt-title">{t("How often to check for updates")}</div>
                </div>
                <select value={String(playerLocal.auto_update_hours)} disabled={!!store.playerBusy} aria-label={t("How often to check for updates")} style="width:auto;flex:none"
                  onchange={(e) => void store.runPlayerAction({ kind: "auto-update", on: true, no_window: playerLocal.auto_update_no_window, hours: Number((e.currentTarget as HTMLSelectElement).value) }, t("Automatic address updates are on."))}>
                  <option value="2">{t("Every 2 hours")}</option>
                  <option value="6">{t("Every 6 hours")}</option>
                  <option value="24">{t("Once a day")}</option>
                </select>
              </div>
              <div class="opt-row">
                <div class="grow">
                  <div class="opt-title">{t("Hide the update check's window")}</div>
                  <div class="muted small">{t("Each check opens a PowerShell window for a moment, which can interrupt another game. Some antivirus programs get suspicious when it's hidden. If yours blocks it, automatic updates stop.")}</div>
                </div>
                <button class="switch" role="switch" aria-checked={playerLocal.auto_update_no_window} disabled={!!store.playerBusy}
                  aria-label={t("Hide the update check's window")}
                  onclick={() => { const no_window = !playerLocal.auto_update_no_window; void store.runPlayerAction({ kind: "auto-update", on: true, no_window, hours: playerLocal.auto_update_hours }, no_window ? t("The update check runs without a window.") : t("The update check shows its window.")); }}></button>
              </div>
            {/if}
            {#if playerLocal.bsx && playerLocal.bsx_overlay_installed}
              <div class="opt-row">
                <div class="grow">
                  <div class="opt-title">{t("BSX Overlay (F10)")}</div>
                  <div class="muted small">{t("Experimental in-game window for mods that use it. Off by default.")}</div>
                </div>
                <button class="switch" role="switch" aria-checked={playerLocal.bsx_overlay} disabled={playerBlocked}
                  aria-label={t("BSX Overlay (F10)")}
                  onclick={() => void store.setOverlay(!playerLocal.bsx_overlay)}></button>
              </div>
            {:else if !playerLocal.bsx}
              <div class="opt-row">
                <div class="grow">
                  <div class="opt-title">{t("BSX and Lua")}</div>
                  <div class="muted small">{t("Optional. Install if a mod's page says it needs BSX or Lua.")}</div>
                </div>
                <button disabled={playerBlocked} onclick={() => store.runPlayerAction({ kind: "install", bsx: true }, t("BSX and Lua are installed."))}>{t("Install")}</button>
              </div>
            {/if}
            {#if versions.length}
              <div class="opt-row">
                <div class="grow">
                  <div class="opt-title">{t("Data for another game version")}</div>
                  <div class="muted small">{t("Only if you play an older version of the game or switch between versions. CDAL uses the data that matches the game you start.")}</div>
                  <select value={dataVersion} disabled={!!store.playerBusy} aria-label={t("Game version")} style="max-width:380px;margin-top:8px"
                    onchange={(e) => (chosenVersion = (e.currentTarget as HTMLSelectElement).value)}>
                    {#each versions as v (v.build)}<option value={v.build}>{versionLabel(v)}</option>{/each}
                  </select>
                </div>
                <button disabled={playerBlocked} onclick={() => store.runPlayerAction({ kind: "data-for", build: dataVersion }, t("CDAL's data for game version {build} is installed.", { build: dataVersion }))}>{haveData.includes(dataVersion) ? t("Download again") : t("Download")}</button>
              </div>
            {/if}
            <div class="opt-row">
              <div class="grow">
                <div class="opt-title">{t("Repair CDAL files")}</div>
                <div class="muted small">{t("Downloads CDAL's data again and puts back missing or changed CDAL and BSX files. Doesn't update or fix individual mods; your scripts and settings stay.")}</div>
              </div>
              <button disabled={playerBlocked} onclick={() => { store.page = "player"; void store.runPlayerAction({ kind: "repair", bsx: false }, t("CDAL is repaired.")); }}>{t("Repair CDAL")}</button>
            </div>
          </div>

          <div class="card section">
            <div class="opt-row">
              <div class="grow">
                <div class="opt-title">{t("Uninstall")}</div>
                <div class="muted small">{t("Remove BSX only, or CDAL and BSX. Your game, other mods and the ASI loader stay.")}</div>
              </div>
              {#if !removing}
                <button class="danger" disabled={playerBlocked} onclick={() => (removing = true)}><Icon name="trash" size={15} />{t("Uninstall…")}</button>
              {/if}
            </div>
            {#if removing}
              <div class="confirm">
                <strong>{t("Are you sure?")}</strong>
                {#if playerLocal.bsx}
                  <label class="tick"><input type="radio" name="remove" value={true} bind:group={onlyBsx} disabled={!!store.playerBusy} /><span>{t("Only BSX and Lua")} <span class="muted">{t("Mods that need BSX or Lua stop working. CDAL and its other mods keep working.")}</span></span></label>
                  <label class="tick"><input type="radio" name="remove" value={false} bind:group={onlyBsx} disabled={!!store.playerBusy} /><span>{t("CDAL, BSX and Lua")} <span class="muted">{t("Mods that need any of them stop working.")}</span></span></label>
                  <p class="muted small">{t("Other mods and the ASI loader stay.")}</p>
                {:else}
                  <p class="muted small">{t("This removes CDAL from your game. Mods that need it stop working. Other mods and the ASI loader stay.")}</p>
                {/if}
                <label class="tick"><input type="checkbox" bind:checked={deleteMine} disabled={!!store.playerBusy} /><span>{t("Also delete my BSX scripts and settings")} <span class="muted">{t("This can't be undone.")}</span></span></label>
                <div class="row wrap">
                  <button class="danger" disabled={playerBlocked} onclick={uninstallFromSettings}>{#if store.playerBusy}<span class="spin"></span>{/if}{t("Yes, uninstall")}</button>
                  <button disabled={!!store.playerBusy} onclick={() => { removing = false; deleteMine = false; onlyBsx = false; }}>{t("No, keep everything")}</button>
                </div>
              </div>
            {/if}
          </div>
        {:else}
          {@render foldersCard()}
          {@render languageCard()}
        {/if}
      </div>

      <div class="col">
        {#if playerLocal?.cdal_installed}
          {@render foldersCard()}
          {@render languageCard()}
        {/if}
        {@render appearanceCard()}
      </div>
    </div>

    {@render logCard()}
  {:else}
    <div class="settings-grid">
      <div class="col">
        {@render foldersCard()}

        <div class="card section">
          <h2>{t("ID catalog")}</h2>
          <p class="muted">{t("{n} IDs ({retired} retired), builds {builds}. Source: {source}.", { n: store.catalog?.count ?? 0, retired: store.catalog?.retired ?? 0, builds: store.catalog?.builds.map((b) => b.build).join(", ") ?? "", source: store.catalog?.source.kind === "embedded" ? t("built into this Studio") : store.catalog?.source.path ?? "" })}</p>
          <p class="muted">{t("Studio gets the newest list from CDAL's data releases on GitHub by itself, once a day. You can also load one from a new SDK or a repository checkout.")}</p>
          <div class="row wrap"><button class="primary" disabled={updatingIds} onclick={updateIds}>{#if updatingIds}<span class="spin"></span>{:else}<Icon name="refresh" size={16} />{/if}{t("Update from GitHub")}</button>
            <button onclick={loadCatalog}><Icon name="folder" size={16} />{t("Load from a folder…")}</button>
            {#if store.catalog?.source.kind !== "embedded"}<button class="ghost" onclick={builtIn}>{t("Use the built-in catalog")}</button>{/if}</div>
        </div>

        <div class="card section">
          <h2>{t("Mode")}</h2>
          <label class="row" style="color:var(--text)"><input type="checkbox" style="width:auto" checked={store.advanced} onchange={(e) => store.setAdvanced((e.currentTarget as HTMLInputElement).checked)} />{t("Advanced mode")}</label>
          <p class="muted">{t("Off (basic mode): Home with three plain choices, Lua Scripter, then Port, Check and Enroll. On: every step (Set up, Start, Map, Check, Ship), Inspector, ID browser, Live log, the full scan with feature cards, plan details, and every game build's status. The same switch is at the bottom of the sidebar.")}</p>
        </div>
      </div>

      <div class="col">
        {@render languageCard()}
        {@render appearanceCard()}

        <div class="card section">
          <div class="section-title">
            <h2 class="grow">{t("MCP server")}</h2>
            <CopyButton text={mcpConfig} label={t("Copy MCP config")} small={false} />
          </div>
          <p class="muted">{t("Paste into Cursor or Claude Desktop to use CDAL IDs, checks and offline runs as MCP tools.")}</p>
          <p class="muted">For editable UI files, open a folder in UI Designer and choose MCP.</p>
          <pre class="log compact">{mcpConfig}</pre>
        </div>
      </div>
    </div>

    {@render logCard()}
  {/if}
</div>

<style>
  .player-settings { max-width: 1480px; margin: 0 auto; }
  .settings-page { max-width: 1480px; }
  .settings-grid {
    display: grid;
    grid-template-columns: repeat(2, minmax(0, 1fr));
    gap: 20px;
    align-items: start;
  }
  @media (max-width: 980px) { .settings-grid { grid-template-columns: 1fr; } }
  .col { display: grid; gap: 18px; min-width: 0; align-content: start; }
  .opts-card { background: var(--side); }
  .opt-row { display: flex; align-items: center; gap: 16px; padding: 8px 0; }
  .opt-row + .opt-row { border-top: 1px solid var(--line); padding-top: 12px; }
  .opt-title { font-weight: 600; font-size: 13.5px; }
  .small { font-size: 12px; }
  .confirm { border-left: 2px solid var(--fail); padding: 4px 0 4px 14px; display: grid; gap: 10px; }
  .tick { display: flex; align-items: flex-start; gap: 10px; color: var(--text); font-size: 13.5px; cursor: pointer; }
  .tick input { margin-top: 3px; }
  .tick .muted { display: block; font-size: 12px; }
  .kv { display: flex; flex-wrap: wrap; gap: 12px; align-items: center; min-width: 0; }
  .kv > span:first-child { width: 120px; flex: none; }
  .kv > .mono.grow { min-width: 0; overflow-wrap: anywhere; }
  .log { max-height: 440px; font-size: 12px; white-space: pre-wrap; overflow-wrap: anywhere; }
  .log.compact { max-height: 220px; }
</style>
