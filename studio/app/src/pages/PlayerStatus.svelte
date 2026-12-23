<script lang="ts">
  // Companion Status: live IDs progress bar, installed versions, your mods on CDAL, and all enrolled mods.
  import { onMount } from "svelte";
  import Icon from "../lib/Icon.svelte";
  import StateIcon from "../lib/StateIcon.svelte";
  import PluginSettingsModal from "../lib/PluginSettingsModal.svelte";
  import { api, type HubMod, type PluginSettings, type State } from "../lib/api";
  import { store, HUB, REPO_URL, RELEASES_URL, UAL_RELEASES_URL } from "../lib/store.svelte";
  import { t, tn } from "../lib/i18n.svelte";

  const s = $derived(store.player);
  const local = $derived(s?.local ?? null);
  const online = $derived(s?.online ?? null);
  const loader = $derived(s?.loader ?? null);
  const hub = $derived(online?.hub ?? null);
  const busy = $derived(store.playerBusy);
  const blocked = $derived(!!busy || !!local?.game_running);

  let allMods = $state(false);

  onMount(() => void store.refreshPlayer());

  // C++ plugins that describe their settings (BSX_PLUGIN_SETTINGS).
  let plugins = $state<PluginSettings[]>([]);
  let editing = $state<PluginSettings | null>(null);
  const bin64 = $derived(local?.bin64 ?? "");
  $effect(() => {
    const game = bin64;
    void store.filesRevision;
    if (!game) { plugins = []; return; }
    api.pluginSettings(game).then((p) => { if (game === bin64) plugins = p; }).catch(() => { plugins = []; });
  });

  async function checkNow() {
    await store.refreshPlayer(true);
    if (!store.player?.online || store.player.online.error) store.toast(t("Couldn't check for updates. Are you online?"), "error");
    else if (store.player.next === "ready") store.toast(t("You have the newest version."));
  }

  const dataOnline = $derived.by((): string => {
    // An older game version: its data is in the release with every version.
    if (online?.data === "unlisted" && online.versions.some((v) => v.build === local?.game_build)) return t("Ready to install");
    switch (online?.data) {
      case "available": return t("Ready to install");
      case "checking": return t("Being checked after the game update");
      case "publishing": return t("Coming out now");
      case "failed": return t("The CDAL team is fixing it");
      case "unlisted": return t("Not out yet");
      default: return t("Couldn't check");
    }
  });

  const ORDER = { broken: 0, partly: 1, unknown: 2, ok: 3 };
  const listed = $derived([...(hub?.mods ?? [])].sort((a, b) => ORDER[a.state] - ORDER[b.state] || a.name.localeCompare(b.name)));
  const count = (state: string) => listed.filter((m) => m.state === state).length;
  const counts = $derived([
    tn("{n} working", count("ok")),
    count("partly") ? tn("{n} partial", count("partly")) : "",
    count("broken") ? tn("{n} broken", count("broken")) : "",
  ].filter(Boolean).join(" · "));
  const word = (state: HubMod["state"]) => state === "ok" ? t("Working") : state === "partly" ? t("Partial") : state === "broken" ? t("Broken") : t("Not checked yet");
  const icon = (state: HubMod["state"]): State => state === "ok" ? "ok" : state === "broken" ? "fail" : state === "partly" ? "warn" : "info";

  type Mine = { name: string; url: string; icon: State; text: string; hint?: string; look: boolean; review?: boolean; diag?: boolean };
  const plain = (n: string) => n.toLowerCase().replace(/[^\p{L}\p{N}]/gu, "");
  const mine = $derived((local?.mods ?? []).map((m): Mine => {
    const h = listed.find((x) => plain(x.name) === plain(m.name));
    const base = { name: m.name, url: h?.url ?? "" };
    if (m.needs_bsx) return { ...base, icon: "warn", text: t("Needs BSX and Lua"), hint: t("Install BSX and Lua below or on Home."), look: true };
    if (m.needs_approval) return {
      ...base,
      icon: "warn",
      text: t("Needs your approval"),
      hint: m.needs_native_approval
        ? t("This script asks for full native access. Run Approve BSX scripts.cmd in bin64\\BSX.")
        : t("This script wants to change the game. Click Review to allow it."),
      look: true,
      review: true,
    };
    if (h && (h.state === "broken" || h.state === "partly")) return { ...base, icon: icon(h.state), text: word(h.state), look: true };
    if (m.features_off) return { ...base, icon: "warn", text: tn("{n} features were off last time", m.features_off), look: true, diag: true };
    if (h?.state === "ok") return { ...base, icon: "ok", text: word("ok"), look: false };
    return m.ran ? { ...base, icon: "ok", text: t("Ran last time you played"), look: false } : { ...base, icon: "info", text: t("Not played on this game version yet"), look: false };
  }).sort((a, b) => Number(b.look) - Number(a.look)));

  const idPct = $derived(hub && hub.total > 0 ? Math.min(100, Math.round((hub.ready / hub.total) * 100)) : 0);
  const statusHeadline = $derived.by((): string => {
    if (s?.next === "wait-for-data") return t("Waiting for new game data");
    if (hub?.updating) return t("Fixes are still coming in");
    if (hub && hub.total > 0) return t("Everything is ready");
    if (online?.error) return t("Couldn't reach the status website");
    return t("Game status");
  });

  function modSub(m: HubMod): string {
    const parts: string[] = [];
    if (m.author) parts.push(t("By {author}", { author: m.author }));
    if (m.features_total > 0) {
      parts.push(
        m.features_ok === m.features_total
          ? tn("All {n} features work", m.features_total)
          : t("{ok} of {total} features work", { ok: m.features_ok, total: m.features_total }),
      );
    }
    return parts.join(". ");
  }

  const loaderText = $derived.by((): string => {
    if (!loader) return t("Unknown");
    if (loader.state === "working") {
      const name = loader.files.length ? loader.files.join(", ") : "OptiScaler";
      const withVer = loader.version ? `${name}, v${loader.version}` : name;
      return loader.duplicate ? `${withVer} (${t("Duplicate")})` : withVer;
    }
    if (loader.state === "opti-scaler") return "OptiScaler";
    if (loader.state === "switched-off") return t("Switched off");
    return t("Not installed");
  });
</script>

<div class="page status-page">
  <div class="page-head">
    <h1>{t("Status")}</h1>
    <p class="lead">{t("What works on your game version, straight from the CDAL project.")}</p>
  </div>

  <div class="status-grid" class:single={!local || !loader}>
    <div class="col">
      <div class="card section id-card">
        <div class="row wrap">
          <div class="grow">
            <h2 class="big-title">{statusHeadline}</h2>
            <p class="muted">
              {#if hub?.game_version && hub?.date}
                {t("Game version {ver} ({build}). Data from {date}.", { ver: hub.game_version, build: local?.game_build ?? "?", date: hub.date })}
              {:else if local?.game_build}
                {t("Game version {build}", { build: local.game_build })}
              {:else}
                {t("Choose your game folder on Home to match your game version.")}
              {/if}
            </p>
          </div>
          {#if s?.next === "wait-for-data"}
            <span class="pill fail">{t("Updating")}</span>
          {:else if hub?.updating}
            <span class="pill warn">{t("Fixes in progress")}</span>
          {:else if hub && hub.total > 0}
            <span class="pill ok">{t("Ready")}</span>
          {/if}
        </div>

        {#if hub && hub.total > 0}
          <div class="id-bar"><div class="id-fill" class:updating={hub.updating} style="width:{idPct}%"></div></div>
          <div class="kpis">
            <div class="kpi">
              <div class="kpi-v">{hub.ready.toLocaleString()}</div>
              <div class="kpi-k">{t("IDs working")}</div>
            </div>
            <div class="kpi">
              <div class="kpi-v" class:warn={hub.fixing > 0}>{hub.fixing.toLocaleString()}</div>
              <div class="kpi-k">{t("Being fixed")}</div>
            </div>
            <div class="kpi">
              <div class="kpi-v">{hub.total.toLocaleString()}</div>
              <div class="kpi-k">{t("In total")}</div>
            </div>
          </div>
          <p class="muted small">{t("IDs are the spots in the game that mods connect to. A game update can move them, and CDAL finds them again.")}</p>
        {:else if online?.error}
          <p class="muted small">{online.error}</p>
        {/if}

        <div class="row wrap">
          <button class="small" onclick={() => store.openExternal(HUB)}><Icon name="external" size={14} />{t("Mod status website")}</button>
          <button class="small" onclick={() => store.openExternal(RELEASES_URL)}><Icon name="external" size={14} />{t("Releases & downloads")}</button>
          <button class="small" onclick={() => store.openExternal(REPO_URL)}><Icon name="external" size={14} />{t("CDAL on GitHub")}</button>
        </div>
      </div>

      {#if local && loader}
        <div class="card section">
          <div class="section-title">
            <h2 class="grow">{t("Your versions")}</h2>
            <button class="small" disabled={store.playerChecking || !!busy} onclick={checkNow}>
              {#if store.playerChecking}<span class="spin"></span>{:else}<Icon name="refresh" size={14} />{/if}{t("Check for updates")}
            </button>
            {#if s?.next === "update"}
              <button class="primary small" disabled={blocked} onclick={() => store.runPlayerAction({ kind: "install", bsx: false }, t("CDAL is up to date."))}>{t("Update")}</button>
            {/if}
          </div>
          <div class="list">
            <div class="item">
              <StateIcon state={!local.cdal_installed ? "info" : s?.next === "update" && local.data_matches ? "warn" : "ok"} />
              <div class="grow">
                <strong>CDAL</strong>
                <div class="muted small">
                  {#if !local.cdal_installed}{t("Not installed")}
                  {:else if online?.newest && local.cdal && online.newest !== local.cdal && s?.next === "update"}{t("{have} ({new} is out)", { have: local.cdal, new: online.newest })}
                  {:else}{local.cdal ? t("{have}, newest version", { have: local.cdal }) : t("Installed")}{/if}
                </div>
              </div>
            </div>
            <div class="item">
              <StateIcon state={local.bsx ? (local.bsx_lua ? "ok" : "warn") : "info"} />
              <div class="grow">
                <strong>{t("BSX and Lua")}</strong>
                <div class="muted small">
                  {#if !local.bsx}{t("Not installed (optional)")}
                  {:else if !local.bsx_lua}{t("BSX installed, but BSX.Lua.dll is missing")}
                  {:else}{[local.bsx_version ?? t("Installed"), t("with Lua")].join(", ")}{/if}
                </div>
              </div>
              {#if !local.bsx && local.cdal_installed}
                <button class="small" disabled={blocked} onclick={() => store.runPlayerAction({ kind: "install", bsx: true }, t("BSX and Lua are installed."))}>{t("Install")}</button>
              {/if}
            </div>
            <div class="item">
              <StateIcon state={local.data_matches ? "ok" : local.cdal_installed ? "warn" : "info"} />
              <div class="grow">
                <strong>{t("Game data")}</strong>
                <div class="muted small">{local.data_matches ? t("Matches your game version") : dataOnline}</div>
              </div>
            </div>
            <div class="item">
              <StateIcon state={loader.state === "working" && !loader.duplicate ? "ok" : "warn"} />
              <div class="grow">
                <strong>{t("ASI loader")}</strong>
                <div class="muted small">{loaderText}</div>
              </div>
              {#if loader.can_install}
                <button class="small" disabled={blocked} onclick={() => void store.addLoader()}>{t("Install")}</button>
              {/if}
              <button class="small ghost" onclick={() => store.openExternal(UAL_RELEASES_URL)}>
                <Icon name="external" size={13} />{t("UAL releases")}
              </button>
            </div>
          </div>
        </div>
      {/if}
    </div>

    {#if local && loader}
      <div class="col">
        <div class="card section">
          <div class="section-title">
            <h2 class="grow">{t("Your mods on CDAL")}</h2>
            {#if listed.length}
              <span class="muted small">{counts}</span>
              <button class="small" onclick={() => (allMods = !allMods)}>
                {allMods ? t("Hide all enrolled mods") : t("Show all {n} enrolled mods", { n: listed.length })}
              </button>
            {/if}
            <button class="small" disabled={!!busy} onclick={() => void store.pickScriptZip()}>
              <Icon name="plus" size={14} />{t("Install BSX script…")}
            </button>
          </div>
          {#if mine.length}
            <div class="list">
              {#each mine as m (m.name)}
                <div class="item">
                  <StateIcon state={m.icon} />
                  <div class="grow">
                    {#if m.url}<button class="link strong" onclick={() => store.openExternal(m.url)}>{m.name}</button>{:else}<strong>{m.name}</strong>{/if}
                    {#if m.hint}<div class="muted small">{m.hint}</div>{/if}
                  </div>
                  <span class="val {m.icon}">{m.text}</span>
                  {#if m.review}<button class="small" onclick={() => (store.reviewModal = true)}>{t("Review")}</button>{/if}
                  {#if m.diag}<button class="small" onclick={() => (store.page = "lastrun")}>{t("See what happened")}</button>{/if}
                </div>
              {/each}
            </div>
          {:else}
            <p class="muted">{t("None yet. Install a mod that uses CDAL, and it shows up here.")}</p>
          {/if}
        </div>

        {#if plugins.length}
          <div class="card section">
            <h2>{t("Mod settings")}</h2>
            <p class="muted small">{t("Settings of your BSX plugins. The game reads them when it starts.")}</p>
            <div class="list">
              {#each plugins as p (p.file)}
                <div class="item">
                  <div class="grow">
                    <strong>{p.title}</strong>
                    {#if p.error}<div class="muted small">{t("Can't change these settings: {reason}", { reason: p.error })}</div>{/if}
                  </div>
                  <button class="small" disabled={!!p.error} aria-label={t("Change settings of {name}", { name: p.title })} onclick={() => (editing = p)}>{t("Settings")}</button>
                </div>
              {/each}
            </div>
          </div>
        {/if}
      </div>
    {/if}
  </div>

  {#if allMods && listed.length}
    <div class="card section">
      <div class="section-title">
        <h2 class="grow">{t("All enrolled mods")}</h2>
        <span class="muted small">{counts}</span>
        <button class="small" onclick={() => (allMods = false)}>{t("Hide all enrolled mods")}</button>
      </div>
      <div class="enrolled-grid">
        {#each listed as m (m.name)}
          {@const sub = modSub(m)}
          <div class="enrolled-item">
            <StateIcon state={icon(m.state)} />
            <div class="grow">
              {#if m.url}<button class="link strong" onclick={() => store.openExternal(m.url)}>{m.name}</button>{:else}<strong>{m.name}</strong>{/if}
              {#if sub}<div class="muted small">{sub}</div>{/if}
            </div>
            <span class="val {icon(m.state)}">{word(m.state)}</span>
          </div>
        {/each}
      </div>
      <p class="muted small">{t("Working means CDAL has the addresses the mod needs on your game version. It isn't a test in the game.")}</p>
    </div>
  {/if}
</div>

{#if editing}
  <PluginSettingsModal page={editing} game={bin64} onclose={() => (editing = null)}
    onsaved={(saved) => { plugins = plugins.map((p) => (p.file === saved.file ? saved : p)); editing = null; }} />
{/if}

<style>
  .status-page { max-width: 1480px; margin: 0 auto; }
  .status-grid {
    display: grid;
    grid-template-columns: minmax(360px, 460px) minmax(0, 1fr);
    gap: 20px;
    align-items: start;
  }
  @media (min-width: 1320px) {
    .status-grid { grid-template-columns: minmax(400px, 500px) minmax(0, 1fr); }
  }
  @media (max-width: 960px) {
    .status-grid { grid-template-columns: 1fr; }
  }
  .status-grid.single { grid-template-columns: minmax(0, 760px); justify-content: center; }
  .col { display: grid; gap: 18px; min-width: 0; align-content: start; }
  .id-card { background: var(--side); padding: 18px 20px; gap: 14px; }
  .big-title { font-size: 20px; font-weight: 700; margin-bottom: 3px; }
  .id-bar { height: 7px; border-radius: 999px; background: var(--bg); border: 1px solid var(--line); overflow: hidden; }
  .id-fill { height: 100%; background: var(--accent); border-radius: 999px; transition: width .25s ease; }
  .id-fill.updating { background: var(--warn); }
  .kpis { display: grid; grid-template-columns: repeat(3, minmax(0, 1fr)); gap: 16px; padding-top: 2px; }
  .kpi-v { font-size: 24px; font-weight: 700; font-variant-numeric: tabular-nums; line-height: 1.15; }
  .kpi-v.warn { color: var(--warn); }
  .kpi-k { font-size: 12px; color: var(--muted); margin-top: 2px; }
  .list { display: grid; }
  .item { display: flex; align-items: center; gap: 12px; padding: 10px 2px; border-top: 1px solid var(--line); }
  .item:first-child { border-top: none; }
  .enrolled-grid {
    display: grid;
    grid-template-columns: repeat(auto-fill, minmax(340px, 1fr));
    gap: 8px 20px;
  }
  .enrolled-item {
    display: flex;
    align-items: center;
    gap: 10px;
    padding: 9px 10px;
    border: 1px solid var(--line);
    border-radius: var(--radius);
    background: var(--side);
    min-width: 0;
  }
  .strong { font-weight: 600; }
  .val { text-align: right; font-size: 12.5px; font-weight: 500; white-space: nowrap; }
  .val.ok { color: var(--ok); }
  .val.warn { color: var(--warn); }
  .val.fail { color: var(--fail); }
  .val.info { color: var(--muted); }
  .small { font-size: 12px; }
</style>
