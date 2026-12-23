<script lang="ts">
  import { onDestroy } from "svelte";
  import Icon from "../lib/Icon.svelte";
  import { api, pickFolder, type HookEntry } from "../lib/api";
  import { store } from "../lib/store.svelte";
  import { t, tn } from "../lib/i18n.svelte";

  let entries = $state<HookEntry[]>([]);
  let end = 0;
  let head = 0;
  let path = $state("");
  let exists = $state(false);
  let error = $state("");
  let mine = $state(false);
  let problems = $state(false);
  let paused = $state(false);
  let skipped = $state(0);
  let restarts = $state(0);
  let modLog = $state<string[]>([]);
  let modLogPath = $state("");

  // One read at a time, every second: a slow disk never piles reads up.
  let alive = true;
  async function poll() {
    if (!paused && store.game) {
      try {
        const c = await api.hooksRead(store.game, end, head);
        path = c.path;
        exists = c.exists;
        if (c.exists) {
          if (c.restarted) {
            entries = []; // a new log: the game started again
            restarts += 1;
          }
          if (c.skipped) skipped = c.skipped;
          if (c.entries?.length) entries = [...entries, ...c.entries].slice(-3000);
          end = c.end ?? 0;
          head = c.head ?? 0;
        }
        error = "";
        if (store.modName) {
          const guess = await api.join(store.game, `${store.modName.replace(/[^A-Za-z0-9_-]/g, "")}.log`);
          const p = modLogPath || guess;
          if (await api.exists(p)) {
            modLogPath = p;
            modLog = await api.tail(p, 60);
          }
        }
      } catch (e) {
        error = String(e);
      }
    }
    if (alive) setTimeout(poll, 1000);
  }
  void poll();
  onDestroy(() => (alive = false));

  const owner = $derived(store.modName.trim());
  const shown = $derived(
    entries.filter((e) => (!mine || !owner || e.owner === owner || e.chain.includes(owner)) && (!problems || ["refused", "foreign", "note"].includes(e.kind))),
  );
  // The newest refusals, each reason once.
  const problemsList = $derived.by(() => {
    const seen = new Set<string>();
    const out: HookEntry[] = [];
    for (const e of [...entries].reverse()) {
      if (e.kind !== "refused" || seen.has(e.text)) continue;
      seen.add(e.text);
      out.push(e);
      if (out.length === 5) break;
    }
    return out;
  });
  const summary = $derived({
    hooks: entries.filter((e) => e.kind === "hook").length,
    patches: entries.filter((e) => e.kind === "patch").length,
    refused: entries.filter((e) => e.kind === "refused"),
    foreign: entries.filter((e) => e.kind === "foreign").length,
    mineCount: owner ? entries.filter((e) => e.owner === owner && (e.kind === "hook" || e.kind === "patch")).length : 0,
  });
  // Follow new lines only while the view is at the bottom, so reading older lines isn't interrupted.
  let box: HTMLDivElement | undefined = $state();
  let follow = $state(true);
  $effect(() => {
    void shown.length;
    if (box && follow) queueMicrotask(() => box && (box.scrollTop = box.scrollHeight));
  });
  function onScroll() {
    if (box) follow = box.scrollHeight - box.scrollTop - box.clientHeight < 40;
  }
</script>

<div class="page wide live-page">
  <div class="page-head">
    <h1>{t("Live log")}</h1>
    <p class="lead">{t("Follows CDAL\\hooks.log while you play: every hook and patch placed through CDAL, its owner and chain, every refusal with its reason, and mods that hooked the same place without CDAL.")}</p>
  </div>

  {#if !store.game}
    <div class="card empty">{t("Studio doesn't know where the game is.")} <button class="link" onclick={async () => { const f = await pickFolder(t("Choose the game's bin64 folder")); if (f) await store.useGame(f); }}>{t("Choose its bin64 folder")}</button>.</div>
  {:else}
    <div class="stats">
      <div class="card stat"><div class="v">{summary.hooks}</div><div class="k">{t("hooks")}</div></div>
      <div class="card stat"><div class="v">{summary.patches}</div><div class="k">{t("patches")}</div></div>
      <div class="card stat"><div class="v" style="color:{summary.refused.length ? 'var(--fail)' : 'inherit'}">{summary.refused.length}</div><div class="k">{t("refused")}</div></div>
      <div class="card stat"><div class="v" style="color:{summary.foreign ? 'var(--warn)' : 'inherit'}">{summary.foreign}</div><div class="k">{t("hooked outside CDAL")}</div></div>
      {#if owner}<div class="card stat"><div class="v">{summary.mineCount}</div><div class="k" title={owner}>{t("placed by your mod")}</div></div>{/if}
    </div>

    {#if summary.refused.length}
      <div class="card section bad">
        <h2>{t("What went wrong ({n})", { n: summary.refused.length })}</h2>
        {#each problemsList as r}
          <div class="prob">
            <div><strong>{r.owner ?? t("A mod")}</strong> <span class="mono small muted">{r.text.replace(/^refused /, "")}</span>
              {#if r.id}<button class="link small" onclick={() => store.showId(r.id!)}>{t("ID {id} in the ID browser", { id: r.id })}</button>{/if}
            </div>
            {#if r.advice}<div class="advice">{r.advice}</div>{/if}
          </div>
        {/each}
      </div>
    {/if}

    <div class="card logcard">
      <div class="toolbar">
        <div class="mono faint small path" title={path}>{exists ? path : t("{path}: not written yet. Start the game with a mod that hooks through CDAL.", { path: path || "CDAL\\hooks.log" })}</div>
        <div class="row wrap">
        <label class="chk" title={owner ? t("Lines with owner {owner}", { owner }) : t("Open your mod first")}><input type="checkbox" bind:checked={mine} disabled={!owner} />{t("Only my mod")}</label>
        <label class="chk"><input type="checkbox" bind:checked={problems} />{t("Only problems")}</label>
        <button class="small" onclick={() => (paused = !paused)}><Icon name={paused ? "play" : "x"} size={14} />{paused ? t("Resume") : t("Pause")}</button>
        <button class="small" onclick={() => { entries = []; }}>{t("Clear view")}</button>
        <button class="small" onclick={() => path && api.openFolder(path)} disabled={!exists}><Icon name="folder" size={14} />{t("Folder")}</button>
        </div>
      </div>
      {#if error}<div class="err">{t("Can't read the log: {error}", { error })}</div>{/if}
      {#if skipped || restarts}
        <div class="faint small note">
          {#if restarts}{tn("The game started again {n} times while this page was open; showing the newest log.", restarts)}{/if}
          {#if skipped}{t("The log is long: showing its newest lines.")}{/if}
        </div>
      {/if}
      {#if !follow}<button class="small jump" onclick={() => { follow = true; if (box) box.scrollTop = box.scrollHeight; }}>{t("Jump to the newest lines")}</button>{/if}
      <div class="log mono" bind:this={box} onscroll={onScroll}>
        {#each shown as e}
          <div class="ln {e.kind}" class:me={owner && e.owner === owner} title={e.advice ?? ""}><span class="tm">{e.time.slice(11)}</span><span class="k">{e.kind}</span><span class="tx">{e.text}</span></div>
        {/each}
        {#if !shown.length}<div class="faint" style="padding:16px">{exists ? t("Nothing to show with these filters.") : t("Waiting for the game…")}</div>{/if}
      </div>
    </div>

    {#if modLog.length}
      <div class="card section modcard">
        <h2>{modLogPath.split(/[\\/]/).pop()}</h2>
        <pre class="modlog">{modLog.join("\n")}</pre>
      </div>
    {/if}
  {/if}
</div>

<style>
  .live-page { display: flex; flex-direction: column; height: 100%; min-height: 0; }
  .page-head, .stats, .bad, .modcard { flex: none; }
  .bad { border-left: 3px solid var(--fail); max-height: 26vh; overflow: auto; }
  .logcard { position: relative; min-width: 0; flex: 1 1 260px; min-height: 260px; display: flex; flex-direction: column; overflow: hidden; }
  .toolbar { padding: 8px 12px; border-bottom: 1px solid var(--line); display: grid; gap: 6px; min-width: 0; flex: none; }
  .path { overflow: hidden; text-overflow: ellipsis; white-space: nowrap; }
  .wrap { flex-wrap: wrap; }
  .chk { display: inline-flex; flex-direction: row; gap: 6px; align-items: center; color: var(--text); font-weight: 400; white-space: nowrap; }
  .chk input { width: auto; }
  .small { font-size: 12px; }
  .log { flex: 1 1 0; min-height: 0; overflow: auto; padding: 8px 0; font-size: 12px; }
  .ln { display: flex; gap: 10px; padding: 2px 14px; }
  .ln:hover { background: var(--panel-2); }
  .tm { color: var(--muted); flex: none; }
  .ln .k { width: 62px; flex: none; color: var(--muted); text-transform: uppercase; font-size: 10.5px; padding-top: 1px; }
  .tx { white-space: pre-wrap; word-break: break-word; min-width: 0; flex: 1; }
  .ln.hook .k, .ln.patch .k { color: var(--ok); }
  .ln.refused { background: var(--fail-soft); } .ln.refused .k { color: var(--fail); }
  .ln.foreign .k, .ln.note .k { color: var(--warn); }
  .ln.me .tx { font-weight: 600; }
  .err { color: var(--fail); padding: 8px 14px; flex: none; }
  .note { padding: 6px 14px; border-bottom: 1px solid var(--line); flex: none; }
  .prob { display: grid; gap: 4px; padding: 8px 0; border-top: 1px solid var(--line); }
  .prob:first-of-type { border-top: none; }
  .advice { color: var(--text); }
  .jump { position: absolute; right: 18px; bottom: 14px; z-index: 2; box-shadow: var(--shadow); }
  .modlog { max-height: min(260px, 28vh); }
</style>
