<script lang="ts">
  // Guided bug report dialog: pre-fills the CDAL GitHub issue template (beta-report.yml) from local state
  // and redacted diagnostics, opens the pre-filled GitHub form in the browser, or copies a full report for Discord.
  import Icon from "./Icon.svelte";
  import CopyButton from "./CopyButton.svelte";
  import { api } from "./api";
  import { store, DISCORD_INVITE, REPO_URL } from "./store.svelte";
  import { t } from "./i18n.svelte";

  let title = $state("");
  let game = $state("");
  let cdal = $state("");
  let mods = $state("");
  let what = $state("");
  let logs = $state("");
  let loading = $state(false);
  let lastOpened = $state(false);

  // Keep total query string safely under browser/Windows/GitHub URL limits (~4,000 chars).
  const MAX_URL_LEN = 3800;

  function buildDefaults() {
    const p = store.player;
    const local = p?.local ?? null;
    const hub = p?.online?.hub ?? null;
    const loader = p?.loader ?? null;
    const docGame = store.doctor?.game ?? null;

    const build = local?.game_build ?? docGame?.build ?? "";
    game = hub?.game_version && build
      ? `${hub.game_version} (${build})`
      : build || hub?.game_version || "";

    const verParts: string[] = [];
    if (local?.cdal) verParts.push(`CDAL ${local.cdal}`);
    else if (local?.cdal_installed) verParts.push("CDAL (installed)");
    if (local?.bsx) {
      const bsxVer = local.bsx_version ? `BSX ${local.bsx_version}` : "BSX";
      verParts.push(local.bsx_lua ? `${bsxVer} (with Lua)` : `${bsxVer} (Lua missing)`);
    }
    if (local?.cdal_installed) {
      verParts.push(local.data_matches ? "game data matches" : "game data pending/outdated");
    }
    cdal = verParts.join(", ");

    const modLines: string[] = [];
    if (loader) {
      const loaderFiles = loader.files.length ? loader.files.join(", ") : loader.state;
      modLines.push(`ASI loader: ${loaderFiles}${loader.duplicate ? " (duplicate)" : ""}`);
    }
    if (local?.mods?.length) {
      modLines.push(
        ...local.mods.map((m) => {
          const flags: string[] = [];
          if (m.version) flags.push(`v${m.version}`);
          if (m.needs_bsx) flags.push("needs BSX");
          if (m.needs_approval) flags.push(m.needs_native_approval ? "needs native approval" : "needs approval");
          if (m.features_off > 0) flags.push(`${m.features_off} features off`);
          return flags.length ? `- ${m.name} (${flags.join(", ")})` : `- ${m.name}`;
        }),
      );
    }
    mods = modLines.join("\n");
  }

  async function loadDiagnostics() {
    loading = true;
    try {
      const parts: string[] = [];
      const diag = await api.diagnostics();
      parts.push(diag.trim());
      if (store.game) {
        const lr = await api.lastRunRead(store.game, null).catch(() => null);
        const run = lr?.selected;
        if (run) {
          const off = run.features.filter((f) => f.state !== "on");
          const lines = [
            "Last game run:",
            `  State: ${run.state}${run.ended ? ` (${run.ended})` : ""}, build ${run.build || "?"}, matched: ${run.build_matched ? "yes" : "no"}`,
            `  CDAL: ${run.cdal || "?"}, hooks: ${run.hooks}, refused: ${run.refused}, features off: ${off.length}`,
          ];
          for (const n of run.notes.slice(0, 4)) {
            lines.push(`  Note [${n.kind}] ${n.file}: ${n.headline}`);
            if (n.signature) lines.push(`    Signature: ${n.signature}`);
            if (n.suspects.length) lines.push(`    Suspects: ${n.suspects.join(", ")}`);
          }
          for (const f of off.slice(0, 10)) {
            lines.push(`  Off: ${f.owner || f.module} / ${f.feature || "(require)"}: ${f.reason}`);
          }
          parts.push(lines.join("\n"));
        }
      }
      logs = parts.filter(Boolean).join("\n\n");
    } catch (e) {
      store.toast(String(e), "error");
    } finally {
      loading = false;
    }
  }

  $effect(() => {
    const open = store.bugReportModal;
    if (open && !lastOpened) {
      lastOpened = true;
      buildDefaults();
      if (!store.player) {
        void store.refreshPlayer().then(() => {
          if (store.bugReportModal && !cdal && !mods) buildDefaults();
        });
      }
      void loadDiagnostics();
    } else if (!open && lastOpened) {
      lastOpened = false;
    }
  });

  const fullMarkdown = $derived.by(() => {
    const sections = [
      title.trim() ? `# ${title.trim()}` : "",
      `Game version: ${game.trim() || "(not set)"}`,
      `CDAL release: ${cdal.trim() || "(not set)"}`,
      mods.trim() ? `Mods in bin64:\n${mods.trim()}` : "",
      what.trim() ? `What happened:\n${what.trim()}` : "",
      logs.trim() ? `Diagnostics & logs:\n\`\`\`\n${logs.trim()}\n\`\`\`` : "",
    ].filter(Boolean);
    return sections.join("\n\n");
  });

  function buildGitHubUrl(): { url: string; truncated: boolean } {
    const base = `${REPO_URL}/issues/new`;
    const params = new URLSearchParams();
    params.set("template", "beta-report.yml");
    if (title.trim()) params.set("title", title.trim());
    if (game.trim()) params.set("game", game.trim());
    if (cdal.trim()) params.set("cdal", cdal.trim());
    if (mods.trim()) params.set("mods", mods.trim());
    if (what.trim()) params.set("what", what.trim());

    const rawLogs = logs.trim();
    if (!rawLogs) return { url: `${base}?${params.toString()}`, truncated: false };

    const withAll = new URLSearchParams(params);
    withAll.set("logs", rawLogs);
    const fullUrl = `${base}?${withAll.toString()}`;
    if (fullUrl.length <= MAX_URL_LEN) return { url: fullUrl, truncated: false };

    // Binary search the longest prefix of logs that fits inside MAX_URL_LEN.
    const note = "\n\n[Truncated for URL length. The full log was copied to your clipboard: paste it here or attach Collect report.cmd zip.]";
    let lo = 0;
    let hi = rawLogs.length;
    while (lo < hi) {
      const mid = (lo + hi + 1) >> 1;
      const test = new URLSearchParams(params);
      test.set("logs", rawLogs.slice(0, mid) + note);
      if (`${base}?${test.toString()}`.length <= MAX_URL_LEN) lo = mid;
      else hi = mid - 1;
    }
    const finalParams = new URLSearchParams(params);
    finalParams.set("logs", lo > 0 ? rawLogs.slice(0, lo) + note : note.trim());
    return { url: `${base}?${finalParams.toString()}`, truncated: true };
  }

  async function openOnGitHub() {
    const { url, truncated } = buildGitHubUrl();
    if (truncated && logs.trim()) {
      try {
        await navigator.clipboard.writeText(logs.trim());
        store.toast(t("Opened GitHub. The full log was copied to your clipboard so you can paste it if needed."));
      } catch {
        store.toast(t("Opened GitHub. Copy the full report here if GitHub needs more of the log."));
      }
    } else {
      store.toast(t("Opened GitHub with your report filled in."));
    }
    store.openExternal(url);
  }

  async function runCollectReport() {
    if (!store.game) return;
    try {
      await api.runCollectReport(store.game);
      store.toast(t("Started Collect report.cmd. Drag the zip it saves on your Desktop into the GitHub issue."));
    } catch (e) {
      store.toast(String(e), "error");
    }
  }

  async function openCdalFolder() {
    if (!store.game) return;
    try {
      const cdalDir = await api.join(store.game, "CDAL");
      await api.openFolder(cdalDir);
    } catch (e) {
      store.toast(String(e), "error");
    }
  }

  function close() {
    store.bugReportModal = false;
  }

  function onKey(e: KeyboardEvent) {
    if (store.bugReportModal && e.key === "Escape") close();
  }
</script>

<svelte:window onkeydown={onKey} />

{#if store.bugReportModal}
  <!-- svelte-ignore a11y_click_events_have_key_events -->
  <!-- svelte-ignore a11y_no_static_element_interactions -->
  <div class="backdrop" onclick={(e) => { if (e.target === e.currentTarget) close(); }}>
    <div class="modal card" role="dialog" aria-modal="true" aria-labelledby="bug-title">
      <div class="head">
        <div class="grow">
          <h2 id="bug-title">{t("Report a bug")}</h2>
          <p class="muted">{t("Fills in the CDAL bug report on GitHub with your versions and logs (your user folder is hidden). Review it on GitHub and click Create.")}</p>
        </div>
        <button class="ghost small" aria-label={t("Close")} onclick={close}><Icon name="x" size={16} /></button>
      </div>

      <div class="form-grid">
        <label class="full">
          {t("Short summary")}
          <input bind:value={title} placeholder={t("For example: Game crashes on load after patch")} />
        </label>

        <label>
          {t("Game version")}
          <input bind:value={game} placeholder="2.07.03 (1.0.0.4090)" />
        </label>

        <label>
          {t("CDAL and BSX version")}
          <input bind:value={cdal} placeholder="CDAL 0.11.0" />
        </label>

        <label class="full">
          {t("What happened")}
          <textarea rows="4" bind:value={what} placeholder={t("What you did, what you expected, and what happened. For a crash, note when it happened.")}></textarea>
        </label>

        <label class="full">
          {t("Mods and loader (add your mod manager if you use one)")}
          <textarea rows="3" bind:value={mods}></textarea>
        </label>
      </div>

      <details class="diag-box">
        <summary>
          <span>{t("Attached diagnostics and logs")}</span>
          {#if loading}
            <span class="spin"></span>
          {:else}
            <span class="muted small">{t("User folder hidden")}</span>
          {/if}
        </summary>
        <pre class="mono diag-pre">{logs || (loading ? t("Collecting diagnostics…") : t("Empty."))}</pre>
      </details>

      {#if store.game}
        <div class="crash-bar">
          <span class="muted small grow">{t("For crashes, attach the zip that Collect report.cmd saves on your Desktop.")}</span>
          {#if store.player?.local?.has_collect_report}
            <button class="small" onclick={runCollectReport}><Icon name="file" size={13} />{t("Run Collect report.cmd")}</button>
          {/if}
          <button class="small" onclick={openCdalFolder}><Icon name="folder" size={13} />{t("Open CDAL folder")}</button>
        </div>
      {/if}

      <div class="foot">
        <CopyButton text={fullMarkdown} label={t("Copy full report")} small={false} />
        <button onclick={() => store.openExternal(DISCORD_INVITE)}><Icon name="external" size={14} />{t("Ask on Discord")}</button>
        <span class="grow"></span>
        <button onclick={close}>{t("Close")}</button>
        <button class="primary" disabled={loading} onclick={openOnGitHub}>
          <Icon name="external" size={14} />{t("Open on GitHub")}
        </button>
      </div>
    </div>
  </div>
{/if}

<style>
  .backdrop {
    position: fixed;
    inset: 0;
    z-index: 65;
    background: rgba(0, 0, 0, .62);
    display: grid;
    place-items: center;
    padding: 20px;
  }
  .modal {
    width: 100%;
    max-width: 720px;
    max-height: calc(100vh - 40px);
    overflow: auto;
    padding: 20px 22px;
    display: grid;
    gap: 14px;
    background: var(--side);
    border-color: var(--line2);
  }
  .head { display: flex; align-items: flex-start; gap: 12px; }
  .head h2 { font-size: 17px; margin-bottom: 4px; }
  .form-grid {
    display: grid;
    grid-template-columns: repeat(2, minmax(0, 1fr));
    gap: 12px;
  }
  .form-grid .full { grid-column: 1 / -1; }
  @media (max-width: 640px) { .form-grid { grid-template-columns: 1fr; } }
  textarea { resize: vertical; line-height: 1.45; }
  .diag-box {
    border: 1px solid var(--line);
    border-radius: var(--radius);
    background: var(--bg);
    padding: 8px 12px;
  }
  .diag-box summary {
    display: flex;
    align-items: center;
    gap: 8px;
    cursor: pointer;
    font-size: 12.5px;
    font-weight: 500;
  }
  .diag-pre {
    margin-top: 10px;
    max-height: 200px;
    font-size: 11.5px;
    white-space: pre-wrap;
    overflow-wrap: anywhere;
  }
  .crash-bar {
    display: flex;
    align-items: center;
    flex-wrap: wrap;
    gap: 8px;
    padding: 8px 12px;
    border: 1px solid var(--line);
    border-radius: var(--radius);
    background: var(--bg);
  }
  .small { font-size: 12px; }
  .foot { display: flex; align-items: center; flex-wrap: wrap; gap: 8px; padding-top: 4px; }
</style>
