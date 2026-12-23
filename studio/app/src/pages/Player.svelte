<script lang="ts">
  // Companion Home: centered hero status, one primary button, live progress bar, and the 4 component tiles
  // (Loader, CDAL, BSX, Lua). Core decides the next step (studio/core/src/status.rs) and runs changes.
  import { onMount } from "svelte";
  import Icon from "../lib/Icon.svelte";
  import { api, pickFolder, type State } from "../lib/api";
  import { store, UAL_RELEASES_URL } from "../lib/store.svelte";
  import { t, tn } from "../lib/i18n.svelte";

  const s = $derived(store.player);
  const local = $derived(s?.local ?? null);
  const online = $derived(s?.online ?? null);
  const loader = $derived(s?.loader ?? null);
  const hub = $derived(online?.hub ?? null);
  const busy = $derived(store.playerBusy);

  let addBsx = $state(false);
  let keepCurrent = $state(false);

  onMount(() => void store.refreshPlayer());

  async function chooseGame() {
    const f = await pickFolder(t("Choose the game's bin64 folder (it has CrimsonDesert.exe)"), local?.bin64 ?? store.settings.game);
    if (f) await store.useGame(f);
  }

  async function install() {
    const needsLoader = !!loader?.can_install;
    const o = await store.runPlayerAction({ kind: "install", bsx: addBsx }, null);
    if (o) {
      let loaderOk = true;
      if (needsLoader) loaderOk = await store.addLoader(true);
      let autoOk = true;
      if (keepCurrent && !local?.auto_update) autoOk = !!(await store.runPlayerAction({ kind: "auto-update", on: true, no_window: false, hours: 2 }, null));
      if (loaderOk && autoOk) {
        store.toast(o.data_pending ? t("Done. CDAL's data for your game version isn't out yet.") : t("CDAL is installed."));
      }
    }
    addBsx = false;
  }

  async function checkNow() {
    await store.refreshPlayer(true);
    if (!store.player?.online || store.player.online.error) store.toast(t("Couldn't check for updates. Are you online?"), "error");
    else if (store.player.next === "ready") store.toast(t("You have the newest version."));
  }

  const pendingMods = $derived((local?.mods ?? []).filter((m) => m.needs_approval && !m.needs_bsx));
  const pendingChanges = $derived(pendingMods.filter((m) => !m.needs_native_approval && !!m.script_id));
  const pendingApprovals = $derived(pendingMods.length);
  const pendingNames = $derived.by(() => {
    const names = pendingMods.map((m) => m.name);
    if (names.length <= 3) return names.join(", ");
    return `${names.slice(0, 3).join(", ")} +${names.length - 3}`;
  });
  const modsNeedingAttention = $derived((local?.mods ?? []).filter((m) => m.needs_bsx || m.needs_approval || m.features_off > 0).length);
  const crashed = $derived(s?.next === "ready" && !!local?.last_run?.notes);
  const needsClosedGame = $derived(!!local?.game_running && (s?.next === "install" || s?.next === "install-loader" || s?.next === "update"));

  type Hero = {
    tone: State;
    title: string;
    text: string;
    primary?: { label: string; icon?: string; run: () => unknown };
    secondary?: { label: string; icon?: string; run: () => unknown };
  };

  const hero = $derived.by((): Hero => {
    if (!s) return { tone: "info", title: t("Checking your game…"), text: "" };
    if (needsClosedGame) {
      return {
        tone: "warn",
        title: t("Close the game first"),
        text: t("Crimson Desert is open. Save and close it, then carry on here."),
        primary: { label: t("I've closed it"), icon: "refresh", run: () => store.refreshPlayer() },
      };
    }
    switch (s.next) {
      case "install":
        return {
          tone: "info",
          title: t("Ready when you are"),
          text: t("One click sets up CDAL and its game data for Crimson Desert."),
          primary: { label: t("Install CDAL"), icon: "ship", run: install },
        };
      case "install-loader":
        return {
          tone: "warn",
          title: t("Your game needs an ASI loader"),
          text: t("Without one, the game doesn't load CDAL or other .asi mods. Companion can add the official Ultimate ASI Loader (winmm.dll)."),
          primary: { label: t("Add the ASI loader"), icon: "plus", run: () => store.addLoader() },
        };
      case "fix-loader":
        return {
          tone: "warn",
          title: t("Your ASI loader needs a look"),
          text: `${loader?.detail ?? ""} ${loader?.fix ?? ""}`.trim(),
          primary: { label: t("Open the game folder"), icon: "folder", run: () => local && api.openFolder(local.bin64).catch((e) => store.toast(String(e), "error")) },
          secondary: { label: t("Check again"), icon: "refresh", run: checkNow },
        };
      case "update":
        return {
          tone: "warn",
          title: t("An update is ready"),
          text: t("Keeps your mods working with the latest game version and CDAL release."),
          primary: { label: t("Update"), icon: "refresh", run: () => store.runPlayerAction({ kind: "install", bsx: false }, t("CDAL is up to date.")) },
        };
      case "wait-for-data":
        return {
          tone: "fail",
          title: t("The game just updated"),
          text: t("CDAL is still being updated for your game version. Your mods may not work yet; nothing is wrong with your PC."),
          primary: { label: t("Check again"), icon: "refresh", run: checkNow },
          secondary: { label: t("See status"), icon: "activity", run: () => (store.page = "player-status") },
        };
      case "ready":
        if (crashed) {
          return {
            tone: "warn",
            title: t("The game crashed or froze last time"),
            text: t("CDAL wrote down what it saw. Open Help to see what ran or copy a report."),
            primary: { label: t("See what happened"), icon: "history", run: () => (store.page = "lastrun") },
            secondary: { label: t("Check for updates"), icon: "refresh", run: checkNow },
          };
        }
        return {
          tone: modsNeedingAttention ? "warn" : "ok",
          title: modsNeedingAttention ? t("CDAL is ready") : t("You're all set"),
          text: pendingApprovals > 0 && pendingApprovals === modsNeedingAttention
            ? tn("{n} Lua mods need your approval below before they run.", pendingApprovals)
            : modsNeedingAttention
              ? tn("{n} of your mods need a look. Check Status for details.", modsNeedingAttention)
              : t("Everything is installed and matches your game version."),
          primary: { label: t("Check for updates"), icon: "refresh", run: checkNow },
        };
      default:
        return {
          tone: "warn",
          title: t("Where is Crimson Desert?"),
          text: s.games.length
            ? t("Steam has the game in more than one folder. Choose the one you play from.")
            : t("Choose your game's bin64 folder, the one with CrimsonDesert.exe."),
          primary: { label: t("Choose game folder…"), icon: "folder", run: chooseGame },
        };
    }
  });

  // Live progress bar mapping from real updater / loader step events.
  const progress = $derived.by((): { pct: number; label: string } => {
    if (!busy) return { pct: 0, label: "" };
    switch (busy.step) {
      case "check": return { pct: 22, label: t("Checking your game version…") };
      case "download": return { pct: 55, label: busy.detail ? t("Downloading {file}…", { file: busy.detail }) : t("Downloading…") };
      case "install": return { pct: 84, label: busy.detail ? t("Installing {file}…", { file: busy.detail }) : t("Installing…") };
      case "loader": return { pct: 90, label: t("Adding the ASI loader…") };
      case "remove": return { pct: 68, label: t("Removing…") };
      default: return { pct: 14, label: t("Starting…") };
    }
  });

  type Tile = { name: string; status: string; dot: "ok" | "warn" | "fail" | "off"; add?: boolean };
  const tiles = $derived.by((): Tile[] => {
    if (!local || !loader) {
      return [
        { name: t("Loader"), status: t("Waiting for game"), dot: "off" },
        { name: "CDAL", status: t("Waiting for game"), dot: "off" },
        { name: "BSX", status: t("Waiting for game"), dot: "off" },
        { name: "Lua", status: t("Waiting for game"), dot: "off" },
      ];
    }
    const loaderName = loader.files.length ? loader.files.join(", ") : "OptiScaler";
    const loaderTile: Tile = loader.state === "working" && !loader.duplicate
      ? { name: t("Loader"), status: `${t("Ready")} (${loaderName})`, dot: "ok" }
      : loader.duplicate
        ? { name: t("Loader"), status: t("Duplicate"), dot: "warn" }
        : loader.state === "switched-off"
          ? { name: t("Loader"), status: t("Switched off"), dot: "warn" }
          : loader.state === "opti-scaler"
            ? { name: t("Loader"), status: "OptiScaler", dot: "warn" }
            : { name: t("Loader"), status: t("Not installed"), dot: local.cdal_installed ? "fail" : "off" };

    const cdalBehind = !!online?.newest && !!local.cdal && online.newest !== local.cdal && s?.next === "update";
    const cdalTile: Tile = !local.cdal_installed
      ? { name: "CDAL", status: t("Not installed"), dot: "off" }
      : s?.next === "wait-for-data"
        ? { name: "CDAL", status: t("Waiting for data"), dot: "warn" }
        : cdalBehind || !local.data_matches
          ? { name: "CDAL", status: t("Update ready"), dot: "warn" }
          : { name: "CDAL", status: local.cdal ? `${t("Ready")} (${local.cdal})` : t("Ready"), dot: "ok" };

    const bsxBehind = local.bsx && s?.next === "update" && !cdalBehind && local.data_matches;
    const bsxTile: Tile = !local.bsx
      ? { name: "BSX", status: t("Optional"), dot: "off", add: local.cdal_installed && !local.game_running }
      : bsxBehind
        ? { name: "BSX", status: t("Update ready"), dot: "warn" }
        : { name: "BSX", status: local.bsx_version ? `${t("Ready")} (${local.bsx_version})` : t("Ready"), dot: "ok" };

    const luaTile: Tile = local.bsx_lua
      ? { name: "Lua", status: t("Ready"), dot: "ok" }
      : local.bsx
        ? { name: "Lua", status: t("File missing"), dot: "fail" }
        : { name: "Lua", status: t("Optional"), dot: "off" };

    return [loaderTile, cdalTile, bsxTile, luaTile];
  });
</script>

<div class="page hero-page">
  <div class="hero" aria-live="polite">
    <div class="wordmark">CDAL <span class="slash">/</span> BSX</div>

    {#if busy}
      <h1 class="status-title">{t("Working on your game")}</h1>
      <p class="status-sub">{t("This usually takes less than a minute.")}</p>
      <div class="progress-wrap">
        <div class="progress-head">
          <span>{progress.label}</span>
          <span class="mono muted">{progress.pct}%</span>
        </div>
        <div class="track"><div class="fill" style="width:{progress.pct}%"></div></div>
      </div>
    {:else}
      <h1 class="status-title" class:bad={hero.tone === "fail"}>{hero.title}</h1>
      {#if hero.text}<p class="status-sub">{hero.text}</p>{/if}

      {#if s?.games.length}
        <div class="game-choices">
          {#each s.games as g}
            <button class="mono folder" onclick={() => store.useGame(g)}><Icon name="folder" size={14} />{g}</button>
          {/each}
        </div>
      {/if}

      <div class="cta-row">
        {#if hero.primary}
          <button class="primary cta" disabled={store.playerChecking} onclick={() => hero.primary?.run()}>
            {#if store.playerChecking && hero.primary.icon === "refresh"}<span class="spin"></span>{:else if hero.primary.icon}<Icon name={hero.primary.icon} size={16} />{/if}{hero.primary.label}
          </button>
        {/if}
        {#if hero.secondary}
          <button class="cta-alt" disabled={store.playerChecking} onclick={() => hero.secondary?.run()}>
            {#if store.playerChecking && hero.secondary.icon === "refresh"}<span class="spin"></span>{:else if hero.secondary.icon}<Icon name={hero.secondary.icon} size={15} />{/if}{hero.secondary.label}
          </button>
        {/if}
      </div>

      {#if (s?.next === "install-loader" || s?.next === "fix-loader") && !needsClosedGame}
        <button class="link small muted" onclick={() => store.openExternal(UAL_RELEASES_URL)}>
          {t("Download Ultimate ASI Loader manually")}
        </button>
      {/if}

      {#if s?.next === "install" && !needsClosedGame}
        <div class="install-opts card">
          <div class="opt-row">
            <div class="grow">
              <div class="opt-title">{t("Also install BSX and Lua")}</div>
              <div class="muted small">{t("Turn on if a mod's page says it needs BSX or Lua. You can add them later.")}</div>
            </div>
            <button class="switch" role="switch" aria-checked={addBsx} aria-label={t("Also install BSX and Lua")} onclick={() => (addBsx = !addBsx)}></button>
          </div>
          {#if !local?.auto_update}
            <div class="opt-row">
              <div class="grow">
                <div class="opt-title">{t("Keep CDAL working after game updates")}</div>
                <div class="muted small">{t("Windows gets CDAL's new addresses automatically, never while you play. DLL updates always ask first.")}</div>
              </div>
              <button class="switch" role="switch" aria-checked={keepCurrent} aria-label={t("Keep CDAL working after game updates")} onclick={() => (keepCurrent = !keepCurrent)}></button>
            </div>
          {/if}
          {#if loader?.can_install}
            <p class="muted small opt-note">{t("Your game has no ASI loader, so Companion also adds the official Ultimate ASI Loader (winmm.dll).")}</p>
          {:else if loader?.state === "working"}
            <p class="muted small opt-note">{t("You already have an ASI loader ({file}), so Companion leaves it as it is.", { file: loader.files.length ? loader.files.join(", ") : "OptiScaler" })}</p>
          {/if}
        </div>
      {/if}
    {/if}

    <div class="tiles">
      {#each tiles as tile}
        <div class="tile card">
          <div class="tile-top">
            <span class="dot {tile.dot}"></span>
            <span class="tile-name">{tile.name}</span>
            {#if tile.add}
              <button class="link small add-link" disabled={!!busy} onclick={() => store.runPlayerAction({ kind: "install", bsx: true }, t("BSX and Lua are installed."))}>{t("Install")}</button>
            {/if}
          </div>
          <div class="tile-val" class:warn={tile.dot === "warn"} class:fail={tile.dot === "fail"}>{tile.status}</div>
        </div>
      {/each}
    </div>

    {#if local?.cdal_installed && !busy}
      {#if pendingApprovals > 0}
        <div class="banner card warn">
          <div class="grow">
            <strong>{tn("{n} Lua mods need your approval", pendingApprovals)}</strong>
            <div class="muted small">{pendingNames} · {t("They stay off until you review and allow them.")}</div>
          </div>
          <div class="banner-actions">
            {#if pendingChanges.length === 1}
              <button class="primary small" disabled={store.approvingScripts} onclick={() => void store.approveAllChangesScripts()}>
                {#if store.approvingScripts}<span class="spin"></span>{/if}{t("Allow")}
              </button>
            {:else if pendingChanges.length > 1}
              <button class="primary small" disabled={store.approvingScripts} onclick={() => void store.approveAllChangesScripts()}>
                {#if store.approvingScripts}<span class="spin"></span>{/if}{t("Allow all ({n})", { n: pendingChanges.length })}
              </button>
            {/if}
            <button class="small" disabled={store.approvingScripts} onclick={() => (store.reviewModal = true)}>{t("Review")}</button>
          </div>
        </div>
      {:else if hub?.updating && hub.total > 0}
        <div class="banner card">
          <div class="grow">
            <strong>{t("{ready} of {total} addresses are ready", { ready: hub.ready.toLocaleString(), total: hub.total.toLocaleString() })}</strong>
            <div class="muted small">{t("Fixes are still coming in for this game version. See what works right now.")}</div>
          </div>
          <button class="small" onclick={() => (store.page = "player-status")}>{t("See status")}</button>
        </div>
      {/if}
    {/if}

    {#if local}
      <div class="game-line muted small">
        <span>{t("Game found:")}</span>
        <span class="mono path">{local.bin64}</span>
        <button class="link" onclick={() => store.openFiles("")}>{t("Browse")}</button>
        <button class="link" onclick={() => api.openFolder(local.bin64).catch((e) => store.toast(String(e), "error"))}>{t("Open folder")}</button>
        <button class="link" onclick={chooseGame}>{t("Change")}</button>
      </div>
    {/if}

    {#if store.playerKept.length}
      <p class="muted small">{t("Still in the game folder: {files}", { files: store.playerKept.join(", ") })}</p>
    {/if}
  </div>
</div>

<style>
  .hero-page { max-width: 1080px; min-height: 100%; align-content: center; margin: 0 auto; padding-top: 28px; padding-bottom: 28px; }
  .hero { display: grid; justify-items: center; text-align: center; gap: 16px; }

  .wordmark {
    font-size: 46px; font-weight: 700; line-height: 1.05; letter-spacing: -0.03em;
    margin-top: 4px;
  }
  .wordmark .slash { color: var(--accent); font-weight: 600; }
  .status-title { font-size: 20px; font-weight: 600; margin: 0; }
  .status-title.bad { color: var(--fail); }
  .status-sub { color: var(--muted); max-width: 620px; font-size: 14px; line-height: 1.5; }

  .cta-row { display: flex; align-items: center; justify-content: center; flex-wrap: wrap; gap: 10px; margin-top: 4px; }
  .cta { padding: 10px 26px; min-height: 40px; font-size: 14.5px; font-weight: 600; border-radius: var(--radius); }
  .cta-alt { padding: 9px 18px; min-height: 40px; font-size: 13.5px; border-radius: var(--radius); }

  .progress-wrap { width: 100%; max-width: 500px; display: grid; gap: 8px; text-align: left; margin: 8px 0; }
  .progress-head { display: flex; justify-content: space-between; align-items: center; gap: 12px; font-size: 13px; }
  .track { height: 7px; border-radius: 999px; background: var(--surface); border: 1px solid var(--line); overflow: hidden; }
  .fill { height: 100%; background: var(--accent); border-radius: 999px; transition: width .25s ease; }

  .install-opts { width: 100%; max-width: 680px; padding: 12px 16px; display: grid; gap: 12px; text-align: left; background: var(--side); }
  .opt-row { display: flex; align-items: center; gap: 14px; }
  .opt-row + .opt-row { padding-top: 12px; border-top: 1px solid var(--line); }
  .opt-title { font-weight: 600; font-size: 13.5px; }
  .opt-note { padding-top: 8px; border-top: 1px solid var(--line); }

  .game-choices { width: 100%; max-width: 560px; display: grid; gap: 8px; }
  .folder { justify-content: flex-start; overflow-wrap: anywhere; text-align: left; padding: 8px 12px; }

  .tiles {
    width: 100%;
    display: grid;
    grid-template-columns: repeat(4, minmax(0, 1fr));
    gap: 10px;
    margin-top: 10px;
    text-align: left;
  }
  @media (max-width: 720px) { .tiles { grid-template-columns: repeat(2, minmax(0, 1fr)); } }
  .tile { padding: 12px 14px; background: var(--side); display: grid; gap: 5px; }
  .tile-top { display: flex; align-items: center; gap: 8px; }
  .tile-name { font-weight: 600; font-size: 13.5px; }
  .add-link { margin-left: auto; }
  .dot { width: 8px; height: 8px; border-radius: 50%; flex: none; background: var(--faint); }
  .dot.ok { background: var(--ok); }
  .dot.warn { background: var(--warn); }
  .dot.fail { background: var(--fail); }
  .tile-val { font-size: 12.5px; color: var(--muted); padding-left: 16px; overflow-wrap: anywhere; }
  .tile-val.warn { color: var(--warn); }
  .tile-val.fail { color: var(--fail); }

  .banner {
    width: 100%;
    padding: 12px 16px;
    display: flex;
    align-items: center;
    flex-wrap: wrap;
    gap: 14px;
    text-align: left;
    background: var(--side);
  }
  .banner.warn { border-color: var(--warn); }
  .banner-actions { display: flex; align-items: center; gap: 8px; flex-wrap: wrap; }

  .game-line { display: flex; align-items: center; justify-content: center; flex-wrap: wrap; gap: 6px; margin-top: 4px; }
  .path { overflow-wrap: anywhere; }
  .small { font-size: 12px; }
</style>
