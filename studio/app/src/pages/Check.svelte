<script lang="ts">
  import { onDestroy } from "svelte";
  import Icon from "../lib/Icon.svelte";
  import StateIcon from "../lib/StateIcon.svelte";
  import CopyButton from "../lib/CopyButton.svelte";
  import PortTodo from "../lib/PortTodo.svelte";
  import BuildCard from "../lib/BuildCard.svelte";
  import WhatsLeft from "../lib/WhatsLeft.svelte";
  import { api, pickFolder, versionCmp } from "../lib/api";
  import { store } from "../lib/store.svelte";
  import { around, t, tn } from "../lib/i18n.svelte";

  let busy = $state(false);
  let error = $state("");
  let auto = $state(false);
  let tick = $state(0);
  const report = $derived(store.check);
  // The CDAL this mod needs against the cdal.dll in the game and the release Studio knows.
  const installed = $derived(store.doctor?.cdal_version ?? null);
  const tooOld = $derived(!!report && !!installed && (versionCmp(installed, report.requires_cdal) ?? 0) < 0);
  const unreleased = $derived(!!report && !!store.doctor?.cdal_known && (versionCmp(report.requires_cdal, store.doctor.cdal_known) ?? 0) > 0);

  async function run(why: "open" | "button" | "saved" = "button") {
    if (!store.project || busy) return;
    const folder = store.project;
    store.checkFor = folder; // set first: a failed check must not retry itself in a loop
    busy = true;
    auto = why === "saved";
    error = "";
    try {
      const r = await api.check(folder);
      if (store.project === folder) store.check = r;
      tick++;
    } catch (e) {
      error = String(e);
      store.check = null;
    } finally {
      busy = false;
    }
  }
  $effect(() => {
    if (store.project && store.project !== store.checkFor && !busy) void run("open");
  });

  // Check again by itself when a source file changes: cheap to look at, every two seconds, while this
  // page is open. A failing look (a folder on a network drive that went away) stops quietly.
  let stamp = "";
  let looking = false;
  const timer = setInterval(async () => {
    if (!store.project || busy || looking) return;
    looking = true;
    try {
      const s = await api.sourceStamp(store.project);
      if (stamp && s !== stamp) void run("saved");
      stamp = s;
    } catch {
      /* logged by the Rust side */
    } finally {
      looking = false;
    }
  }, 2000);
  onDestroy(() => clearInterval(timer));

  async function requestIds() {
    if (!store.settings.sdk) {
      store.toast(t("Choose the unzipped CDAL SDK in Settings first: the request tool is in its tools folder."), "error");
      return;
    }
    try {
      await api.startRequestTool(store.settings.sdk);
      store.toast(t("The request tool started in a PowerShell window. Answer its questions there."), "ok");
    } catch (e) {
      store.toast(String(e), "error");
    }
  }

  const counts = $derived({
    fail: report?.items.filter((i) => i.state === "fail").length ?? 0,
    warn: report?.items.filter((i) => i.state === "warn").length ?? 0,
  });
  // Basic mode folds the passing checks into one line, so only what needs the author shows.
  let showPassing = $state(false);
  const shown = $derived(!report ? [] : store.advanced || showPassing ? report.items : report.items.filter((i) => i.state !== "ok"));
  const passing = $derived(report ? report.items.length - report.items.filter((i) => i.state !== "ok").length : 0);
  const summary = $derived(
    !report ? "" : report.items.map((i) => `- [${i.state === "ok" ? "x" : " "}] ${i.title}: ${i.state}. ${i.detail}`).join("\n") + `\n\n${report.mod_page_line}`,
  );
</script>

<div class="page">
  <div class="page-head">
    <h1>{t("Check")}</h1>
    {#if store.advanced}
    <p class="lead">{t("AGENTS.md's \"Done means\" list, checked against your source. It checks again by itself each time you save a file in the mod's folder, so keep this page open while you port. Fix the red lines; the yellow ones are worth a look.")}</p>
    {:else}
    <p class="lead">{t("Checks the port against CDAL's rules, again each time a file in the mod's folder is saved. Fix the red lines; the yellow ones are worth a look.")}</p>
    {/if}
  </div>

  {#if !store.project}
    <div class="card empty"><p>{t("Open a mod first.")}</p>
      <p style="margin-top:12px"><button class="primary" onclick={async () => { const f = await pickFolder(t("Choose your mod's source folder")); if (f) await store.openProject(f); }}><Icon name="folder" size={16} />{t("Choose folder…")}</button></p></div>
  {:else}
    {#if store.portNote}
      <div class="card section note"><Icon name="ok" size={16} /><span class="grow">{store.portNote}</span><button class="small ghost" aria-label={t("Close")} onclick={() => (store.portNote = null)}><Icon name="x" size={14} /></button></div>
    {:else if store.agentWindow}
      <div class="card section note"><Icon name="robot" size={16} /><span class="grow">{t("{agent} is porting in its own window, titled \"CDAL port\". Answer its questions there. This page only checks the copy each time the agent saves a file.", { agent: store.agentWindow })}</span></div>
    {/if}
    {#if report}<WhatsLeft {report} />{/if}
    <PortTodo {tick} />
    <div class="card section">
      <div class="section-title">
        <h2 class="grow">
          {#if busy && !(auto && report)}{t("Checking…")}{:else if !report}{t("Not checked")}{:else if counts.fail}{t("{n} to fix before you publish", { n: counts.fail })}{:else if counts.warn}{t("Nearly there: {n} to look at", { n: counts.warn })}{:else}{t("Ready to publish")}{/if}
        </h2>
        {#if busy && auto && report}<span class="muted small"><span class="spin"></span> {t("A file changed: checking again…")}</span>{/if}
        {#if report && store.advanced}<CopyButton text={summary} label={t("Copy as a checklist")} />{/if}
        <button class="primary" onclick={() => run()} disabled={busy}>{#if busy}<span class="spin"></span>{:else}<Icon name="refresh" size={16} />{/if}{t("Check again")}</button>
      </div>
      {#if error}<div class="error"><Icon name="warn" size={16} />{error}</div>{/if}
      {#if report}
        <div class="muted">{report.flavor === "lua" ? t("Checked as a BSX Lua script.") : report.flavor === "bsx" ? t("Checked as a BSX plugin.") : t("Checked as a C++ mod.")}</div>
        {#each shown as i (i.id)}
          <div class="item">
            <StateIcon state={i.state} />
            <div class="grow">
              <strong>{i.title}</strong>
              <div class="muted">{i.detail}</div>
              {#if i.at.length}
                <div class="ats">{#each i.at.slice(0, 12) as a}<span class="pill plain mono">{a}</span>{/each}{#if i.at.length > 12}<span class="faint">{t("and {n} more", { n: i.at.length - 12 })}</span>{/if}</div>
              {/if}
            </div>
          </div>
        {/each}
        {#if !store.advanced && passing}
          <div class="item passing"><StateIcon state="ok" /><span class="grow muted">{tn("{n} checks pass.", passing)}</span>
            <button class="link" onclick={() => (showPassing = !showPassing)}>{showPassing ? t("Hide them") : t("Show them")}</button></div>
        {/if}
      {/if}
    </div>

    {#if report}
      {@const [log1, log2] = around(t("Test it in game: load a save, use every feature, then read the {link}. Your hooks show with owner \"{owner}\".", { owner: store.modName || t("your mod's name") }), "link")}
      {@const [req1, req2] = around(t("Ask for CDAL IDs for addresses other mods could use too ({link}), and put the rest in a site pack (docs/guides/PACKS.md)."), "link")}
      <div class="card section">
        <h2>{t("For your mod page and README")}</h2>
        <div class="row wrap"><code class="grow line">{report.mod_page_line}</code><CopyButton text={report.mod_page_line} /></div>
        <p class="muted">{t("Why {version}: {reason}. On Nexus Mods, also add CDAL as a requirement of the file.", { version: report.requires_cdal, reason: report.requires_reason })}</p>
        {#if tooOld}
          <div class="error"><Icon name="warn" size={16} />{t("The cdal.dll in your game is {installed}, older than the {version} this mod needs, so some features will switch off when you test it. Unzip the newest CDAL zip into bin64 first.", { installed: installed ?? "", version: report.requires_cdal })}</div>
        {:else if unreleased}
          <div class="error"><Icon name="warn" size={16} />{t("CDAL {version} isn't released yet (the newest Studio knows is {known}). Players can't run this mod until it is.", { version: report.requires_cdal, known: store.doctor?.cdal_known ?? "" })}</div>
        {:else if installed && versionCmp(installed, report.requires_cdal) !== null}
          <p class="muted"><Icon name="ok" size={14} /> {t("The cdal.dll in your game ({installed}) is new enough to test it.", { installed })}</p>
        {/if}
      </div>
      <BuildCard primary={!counts.fail} />
      <div class="card section">
        <h2>{t("Still to do")}</h2>
        <ul class="muted">
          <li>{log1}<button class="link" onclick={() => (store.page = "log")}>{t("Live log")}</button>{log2}</li>
          <li>{req1}<button class="link" onclick={requestIds}>{t("start the request tool")}</button>{req2}</li>
          <li>{t("Enroll the mod so its status after each game patch is tracked:")} <button class="link" onclick={() => (store.page = "ship")}>{store.advanced ? t("Ship") : t("Enroll")}</button>.</li>
        </ul>
      </div>
      <div class="next row wrap">
        <span class="muted grow">{counts.fail ? t("Fix the red lines first; this page updates as you save.") : t("Next: enroll the mod and test it in game.")}</span>
        <button class:primary={!counts.fail} onclick={() => (store.page = "ship")}>{store.advanced ? t("Ship") : t("Enroll")} <Icon name="start" size={16} /></button>
      </div>
    {/if}
  {/if}
</div>

<style>
  .item { display: flex; gap: 14px; padding: 12px 2px; border-top: 1px solid var(--line); }
  .item.passing { align-items: center; }
  .ats { display: flex; flex-wrap: wrap; gap: 6px; margin-top: 6px; }
  .line { padding: 8px 10px; overflow-wrap: anywhere; }
  .note { display: flex; gap: 10px; align-items: flex-start; border-left: 2px solid var(--ok); overflow-wrap: anywhere; }
  .note .grow { min-width: 0; }
  ul { margin: 0; padding-left: 20px; display: grid; gap: 4px; }
  .error { display: flex; gap: 8px; color: var(--text); background: var(--fail-soft); border-left: 2px solid var(--fail); padding: 8px 12px; border-radius: 2px; }
</style>
