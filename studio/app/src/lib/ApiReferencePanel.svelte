<script lang="ts">
  import CopyButton from "./CopyButton.svelte";
  import {
    BSX_API_CATALOG,
    type BsxApiEntry,
    type BsxApiRequires,
    type BsxApiStatus,
  } from "./bsx_api_catalog";
  import {
    API_GROUPS,
    buildUsageExample,
    categoriesForGroup,
    collectClassFields,
    collectFunctionTypes,
    compareApiEntries,
    functionFieldSearchBlob,
    type ApiGroupId,
  } from "./api_helpers";
  import { highlightLua } from "./highlight";
  import { t } from "./i18n.svelte";

  export interface ApiSnippet {
    group: string;
    name: string;
    summary: string;
    code: string;
  }

  let {
    snippets,
    groupLabels,
    activeTab,
    hasProject = false,
    onInsert,
    onApplyRequires,
  }: {
    snippets: ApiSnippet[];
    groupLabels: { id: string; label: () => string }[];
    activeTab: boolean;
    hasProject?: boolean;
    onInsert: (code: string) => void;
    onApplyRequires: (req: BsxApiRequires) => void | Promise<void>;
  } = $props();

  let apiView = $state<"full" | "recipes" | "guide">("full");
  let apiGroup = $state<ApiGroupId>("all");
  let apiTier = $state<"all" | "safe" | "changes" | "native">("all");
  let apiStatus = $state<"all" | BsxApiStatus>("all");
  let apiNamespace = $state<string>("all");
  let apiFilter = $state("");
  let visibleLimit = $state(60);

  let snippetFilter = $state("");
  let snippetGroup = $state<string>("All");

  let expandedKey = $state<string | null>(null);
  let expandedExample = $state<string | null>(null);
  let expandedEvent = $state<string | null>(null);

  const availableNamespaces = $derived(categoriesForGroup(apiGroup));

  $effect(() => {
    if (apiNamespace !== "all" && !availableNamespaces.includes(apiNamespace)) {
      apiNamespace = "all";
    }
  });

  $effect(() => {
    void apiGroup;
    void apiTier;
    void apiStatus;
    void apiNamespace;
    void apiFilter;
    visibleLimit = 60;
  });

  const sortedFunctions = $derived(
    [...BSX_API_CATALOG.functions].sort(compareApiEntries),
  );

  const filteredApiFunctions = $derived.by<BsxApiEntry[]>(() => {
    if (apiGroup === "events") return [];
    const allowedCats = new Set(availableNamespaces);
    const q = apiFilter.trim().toLowerCase();
    return sortedFunctions.filter((fn) => {
      if (apiGroup !== "all" && !allowedCats.has(fn.category)) return false;
      if (apiTier !== "all" && fn.tier !== apiTier) return false;
      if (apiStatus !== "all" && fn.status !== apiStatus) return false;
      if (apiNamespace !== "all" && fn.category !== apiNamespace) return false;
      if (!q) return true;
      return (
        fn.name.toLowerCase().includes(q) ||
        fn.doc.toLowerCase().includes(q) ||
        fn.detail.toLowerCase().includes(q) ||
        fn.category.toLowerCase().includes(q) ||
        functionFieldSearchBlob(fn).includes(q)
      );
    });
  });

  const visibleApiFunctions = $derived(filteredApiFunctions.slice(0, visibleLimit));

  const filteredApiEvents = $derived.by(() => {
    const q = apiFilter.trim().toLowerCase();
    return BSX_API_CATALOG.events.filter((ev) => {
      if (apiStatus !== "all" && ev.status !== apiStatus) return false;
      if (!q) return true;
      const fields = collectClassFields(ev.payload);
      const fieldHit = fields.some(
        (f) => f.name.toLowerCase().includes(q) || f.doc.toLowerCase().includes(q),
      );
      return (
        ev.name.toLowerCase().includes(q) ||
        ev.payload.toLowerCase().includes(q) ||
        ev.doc.toLowerCase().includes(q) ||
        fieldHit
      );
    });
  });

  const groupLabel = (id: string) => groupLabels.find((g) => g.id === id)?.label() ?? id;

  const filteredSnippets = $derived.by(() => {
    const q = snippetFilter.trim().toLowerCase();
    return snippets.filter((s) => {
      if (snippetGroup !== "All" && s.group !== snippetGroup) return false;
      if (!q) return true;
      return (
        s.name.toLowerCase().includes(q) ||
        s.summary.toLowerCase().includes(q) ||
        s.code.toLowerCase().includes(q)
      );
    });
  });

  function formatNeedsButton(req: BsxApiRequires): boolean {
    return req.uses.length > 0 || req.changes || req.minApi > 1;
  }

  function formatIniBadge(raw: string): string {
    return raw.replace(/^\[(?:Lua|BSX)\]\s*/, "");
  }

  const API_GROUP_LABELS: Record<ApiGroupId, () => string> = {
    all: () => t("All"),
    events: () => t("Events"),
    core: () => t("Core & IO"),
    player: () => t("Player & Combat"),
    world: () => t("World & Systems"),
    ui: () => t("UI, Audio & Draw"),
    hooks: () => t("Hooks & Tweaks"),
    native: () => t("Native"),
  };

  const GUIDE_SECTIONS: {
    title: () => string;
    body: () => string;
    list: (() => string)[];
    code: string;
  }[] = [
    {
      title: () => t("1. Script folder layout"),
      body: () => t("Each script lives in BSX/scripts/<folder>/. Only main.lua (or tweaks.json with data_only=true) and script.json are required; settings.ini and flow.json are optional."),
      list: [
        () => t("script.json: Name, Lua API level, permissions (uses, changes, data_only)."),
        () => t("main.lua: Runs in the sandbox; hooks events and builds overlay UI (enable [Overlay] Enabled=1 for UI)."),
        () => t("settings.ini: User config saved via config.set / config.save or bsx.ui.mcm."),
        () => t("tweaks.json: Optional no-code item, recipe, gameplay & hook overrides."),
      ],
      code: '{\n  "name": "My First Mod",\n  "version": "1.0.0",\n  "lua_api": 8,\n  "uses": ["world", "ui"]\n}',
    },
    {
      title: () => t("2. Safe, Changes & Native tiers"),
      body: () => t("BSX separates reading/UI from gameplay writes so players stay safe:"),
      list: [
        () => t("Safe: Reads, HUD panels, hotkeys & draws. Runs automatically with no approval."),
        () => t("Changes: Tweaks gameplay values or server commands. Uses 1-click player approval + INI toggles (SnapshotProvider=1 / ServerCommands=1)."),
        () => t("Native: Raw memory rules (cdal.rule / pack / mem). Requires manual SHA-256 approval in BSX.Lua.dll.ini."),
      ],
      code: 'bsx.on("world_ready", function(e)\n  local st, err = game.player_state()\n  if not st then bsx.log("Read failed: " .. tostring(err)); return end\n  bsx.log("In town=" .. tostring(st.in_town))\nend)',
    },
    {
      title: () => t("3. Errors & auto-revert"),
      body: () => t("Helpers never crash the game on missing IDs: they return nil, reason. Check the first value before using fields, and note game.tweaks / game.hooks revert automatically on Stop or Reload."),
      list: [],
      code: 'local h, err = game.hooks.add("on_damage", { priority = 10, mult = 1.25 })\nif not h then bsx.log("Hook skipped: " .. tostring(err)) end',
    },
    {
      title: () => t("4. Offline vs Live testing"),
      body: () => t("Use Test Offline to test Lua syntax and MockWorld logic without starting the game. With Crimson Desert running ([Lua] DevMode=1), use Deploy & Approve, Hot Reload, and the bottom Console tab or F10 in-game overlay."),
      list: [],
      code: "",
    },
  ];
</script>

<div class="ref-search">
  <div class="api-subtabs row">
    <button class="head-chip" class:on={apiView === "full"} onclick={() => (apiView = "full")}>
      {t("Full API")} ({BSX_API_CATALOG.functions.length})
    </button>
    <button class="head-chip" class:on={apiView === "recipes"} onclick={() => (apiView = "recipes")}>
      {t("Recipes")} ({snippets.length})
    </button>
    <button class="head-chip" class:on={apiView === "guide"} onclick={() => (apiView = "guide")}>
      {t("Guide")}
    </button>
  </div>

  {#if apiView === "full"}
    <input bind:value={apiFilter} placeholder={t("Filter by name, description, or field…")} />
    <div class="cat-row">
      {#each API_GROUPS as grp}
        <button class="cat-chip" class:on={apiGroup === grp.id} onclick={() => (apiGroup = grp.id)}>
          {#if grp.id === "events"}
            {t("Events")} ({BSX_API_CATALOG.events.length})
          {:else}
            {API_GROUP_LABELS[grp.id]()}
          {/if}
        </button>
      {/each}
    </div>
    <div class="filter-bar">
      {#if apiGroup !== "events"}
        <div class="tier-pills">
          {#each ["all", "safe", "changes", "native"] as tr}
            <button
              class="cat-chip tiny-cap"
              class:on={apiTier === tr}
              onclick={() => (apiTier = tr as "all" | "safe" | "changes" | "native")}
            >{tr === "all" ? t("All tiers") : tr}</button>
          {/each}
        </div>
        <select class="ns-select" bind:value={apiNamespace} aria-label={t("Namespace")}>
          <option value="all">{t("All namespaces")} ({availableNamespaces.length})</option>
          {#each availableNamespaces as cat}
            <option value={cat}>{cat}</option>
          {/each}
        </select>
      {/if}
      <select class="status-select" bind:value={apiStatus} aria-label={t("Status")}>
        <option value="all">{t("All statuses")}</option>
        <option value="preview">{t("Preview (offline)")}</option>
        <option value="known_issue">{t("Known issue")}</option>
      </select>
    </div>
  {:else if apiView === "recipes"}
    <input bind:value={snippetFilter} placeholder={t("Filter helpers…")} />
    <div class="cat-row">
      {#each groupLabels as g}
        <button
          class="cat-chip"
          class:on={snippetGroup === g.id}
          onclick={() => (snippetGroup = g.id)}
        >{g.label()}</button>
      {/each}
    </div>
  {/if}
</div>

<div class="ref-list">
  {#if apiView === "full"}
    {#if apiGroup === "events"}
      {#if !filteredApiEvents.length}
        <div class="muted small">{t("No matching events.")}</div>
      {:else}
        {#each filteredApiEvents as ev}
          {@const code = `bsx.on("${ev.name}", function(e)\n  \nend)`}
          {@const evFields = collectClassFields(ev.payload)}
          <div class="snip-card">
            <div class="snip-head">
              <strong class="mono snip-title">{ev.name}</strong>
              <div class="snip-actions">
                <CopyButton text={code} />
                <button class="small" onclick={() => onInsert(code)} disabled={!activeTab}>{t("Insert")}</button>
              </div>
            </div>
            {#if ev.status}
              <div class="row wrap-row">
                <span class="pill tiny {ev.status === 'known_issue' ? 'fail' : 'warn'}" title={ev.statusNote}>
                  {ev.status === "known_issue" ? t("Known issue") : t("Preview")}
                </span>
              </div>
            {/if}
            {#if ev.statusNote}
              <div class="status-note tiny" class:issue={ev.status === "known_issue"}>{ev.statusNote}</div>
            {/if}
            <div class="muted small">{ev.doc}</div>
            {#if evFields.length}
              <button
                class="link tiny left-align"
                onclick={() => (expandedEvent = expandedEvent === ev.name ? null : ev.name)}
              >
                {ev.payload} ({evFields.length}) {expandedEvent === ev.name ? "▾" : "▸"}
              </button>
              {#if expandedEvent === ev.name}
                <div class="class-fields">
                  {#each evFields as fld}
                    <div class="mono tiny muted">
                      e.{fld.name}: <span class="syn-type">{fld.type}</span>{fld.doc ? `: ${fld.doc}` : ""}
                    </div>
                  {/each}
                </div>
              {/if}
            {:else}
              <span class="mono tiny faint">{ev.payload}</span>
            {/if}
          </div>
        {/each}
      {/if}
    {:else if !filteredApiFunctions.length}
      <div class="muted small">{t("No matching helpers.")}</div>
    {:else}
      <div class="faint tiny row between">
        <span>{t("Showing")} {visibleApiFunctions.length} / {filteredApiFunctions.length}</span>
        {#if filteredApiFunctions.length > visibleLimit}
          <button class="link tiny" onclick={() => (visibleLimit = filteredApiFunctions.length)}>
            {t("Show all")}
          </button>
        {/if}
      </div>
      {#each visibleApiFunctions as fn}
        {@const req = fn.requires}
        {@const typeInfos = collectFunctionTypes(fn)}
        {@const exOpen = expandedExample === fn.name}
        <div class="snip-card">
          <div class="snip-head">
            <strong class="mono snip-title">{fn.name}</strong>
            <div class="snip-actions">
              <CopyButton text={fn.insert} />
              <button class="small" onclick={() => onInsert(fn.insert)} disabled={!activeTab}>{t("Insert")}</button>
            </div>
          </div>

          <div class="row wrap-row">
            <span class="pill tiny {fn.tier === 'native' ? 'fail' : fn.tier === 'changes' ? 'warn' : 'ok'}">{fn.tier}</span>
            {#if fn.status}
              <span class="pill tiny {fn.status === 'known_issue' ? 'fail' : 'warn'}" title={fn.statusNote}>
                {fn.status === "known_issue" ? t("Known issue") : t("Preview")}
              </span>
            {/if}
            {#if req}
              <span class="pill tiny">API {req.minApi}+</span>
              {#each req.uses as u}
                <span class="pill tiny mono req-pill">uses:{u}</span>
              {/each}
              {#each req.ini as ini}
                <span class="pill tiny mono ini-pill">{formatIniBadge(ini)}</span>
              {/each}
              {#if hasProject && formatNeedsButton(req)}
                <button
                  class="mini-add"
                  title={t("Add required API version and uses permissions to script.json")}
                  onclick={() => void onApplyRequires(req)}
                >+ script.json</button>
              {/if}
            {:else if fn.luaApi}
              <span class="mono tiny faint">{fn.luaApi}</span>
            {/if}
          </div>

          {#if fn.statusNote}
            <div class="status-note tiny" class:issue={fn.status === "known_issue"}>{fn.statusNote}</div>
          {/if}

          <div class="mono tiny muted sig-line">{fn.detail}</div>

          {#if fn.doc}
            <div class="muted small api-doc">{fn.doc}</div>
          {/if}

          {#if fn.params.length}
            <div class="param-list">
              {#each fn.params as p}
                <div class="mono tiny muted">
                  <span class="syn-param">{p.name}</span>: <span class="syn-type">{p.type}</span>{p.doc ? `: ${p.doc}` : ""}
                </div>
              {/each}
            </div>
          {/if}

          {#if fn.returns.length}
            <div class="param-list">
              {#each fn.returns as r}
                <div class="mono tiny muted">
                  → {#if r.name}<span class="syn-param">{r.name}</span>: {/if}<span class="syn-type">{r.type}</span>{r.doc ? `: ${r.doc}` : ""}
                </div>
              {/each}
            </div>
          {/if}

          <div class="row wrap-row">
            <button
              class="link tiny left-align"
              onclick={() => (expandedExample = exOpen ? null : fn.name)}
            >
              {t("Example")} {exOpen ? "▾" : "▸"}
            </button>
            {#each typeInfos as info}
              {@const k = `${fn.name}::${info.name}`}
              <button
                class="link tiny left-align mono"
                onclick={() => (expandedKey = expandedKey === k ? null : k)}
              >
                {info.name}{info.kind === "class" ? ` (${info.fields.length})` : ""} {expandedKey === k ? "▾" : "▸"}
              </button>
            {/each}
          </div>

          {#if exOpen}
            {@const exCode = buildUsageExample(fn)}
            <div class="ex-box">
              <pre class="snip-code mono"><code>{@html highlightLua(exCode)}</code></pre>
              <div class="row end">
                <CopyButton text={exCode} />
                <button class="small" onclick={() => onInsert(exCode + "\n")} disabled={!activeTab}>{t("Insert example")}</button>
              </div>
            </div>
          {/if}

          {#each typeInfos as info}
            {@const k = `${fn.name}::${info.name}`}
            {#if expandedKey === k}
              <div class="class-fields">
                {#if info.doc}
                  <div class="tiny muted">{info.doc}</div>
                {/if}
                {#if info.kind === "alias" && info.aliasDef}
                  <div class="mono tiny muted">{info.name} = <span class="syn-type">{info.aliasDef}</span></div>
                {:else}
                  {#each info.fields as fld}
                    <div class="mono tiny muted">
                      .{fld.name}: <span class="syn-type">{fld.type}</span>{fld.doc ? `: ${fld.doc}` : ""}
                    </div>
                  {/each}
                {/if}
              </div>
            {/if}
          {/each}
        </div>
      {/each}

      {#if filteredApiFunctions.length > visibleLimit}
        <button class="secondary load-more" onclick={() => (visibleLimit += 60)}>
          {t("Show more")} ({filteredApiFunctions.length - visibleLimit})
        </button>
      {/if}
    {/if}
  {:else if apiView === "recipes"}
    {#each filteredSnippets as snip}
      <div class="snip-card">
        <div class="snip-head">
          <strong class="mono snip-title">{snip.name}</strong>
          <div class="snip-actions">
            <CopyButton text={snip.code} />
            <button class="small" onclick={() => onInsert(snip.code)} disabled={!activeTab}>{t("Insert")}</button>
          </div>
        </div>
        <div class="snip-meta">
          <span class="snip-tag">{groupLabel(snip.group)}</span>
          <span class="muted small">{snip.summary}</span>
        </div>
        <pre class="snip-code mono"><code>{@html highlightLua(snip.code.trimEnd())}</code></pre>
      </div>
    {/each}
  {:else}
    {#each GUIDE_SECTIONS as sec}
      <div class="snip-card">
        <div class="snip-head">
          <strong class="snip-title">{sec.title()}</strong>
          {#if sec.code}
            <div class="snip-actions">
              <CopyButton text={sec.code} />
              <button class="small" onclick={() => onInsert(sec.code + "\n")} disabled={!activeTab}>{t("Insert")}</button>
            </div>
          {/if}
        </div>
        <div class="small muted api-doc">{sec.body()}</div>
        {#if sec.list.length}
          <ul class="guide-list small muted">
            {#each sec.list as item}
              <li>{item()}</li>
            {/each}
          </ul>
        {/if}
        {#if sec.code}
          <pre class="snip-code mono"><code>{@html highlightLua(sec.code)}</code></pre>
        {/if}
      </div>
    {/each}
  {/if}
</div>

<style>
  .ref-search { padding: 8px 10px; border-bottom: 1px solid var(--line); display: grid; gap: 7px; min-width: 0; }
  .api-subtabs { gap: 4px; flex-wrap: wrap; }
  .head-chip {
    all: unset; cursor: pointer; font-size: 10.5px; text-transform: none; letter-spacing: 0;
    padding: 1px 7px; border-radius: var(--radius-sm); border: 1px solid var(--line2); color: var(--muted);
    white-space: nowrap;
  }
  .head-chip:hover { color: var(--text); background: var(--surface); }
  .head-chip.on { background: var(--sel); color: var(--text); border-color: var(--accent); }
  .cat-row { display: flex; flex-wrap: wrap; gap: 4px; }
  .cat-chip {
    min-height: 20px; padding: 1px 7px; font-size: 11px;
    border: 1px solid var(--line2); background: var(--bg); color: var(--muted);
  }
  .cat-chip.on { background: var(--sel); color: var(--text); border-color: var(--accent); }
  .tiny-cap { text-transform: capitalize; font-size: 10.5px; padding: 1px 6px; }
  .filter-bar { display: flex; flex-wrap: wrap; gap: 6px; align-items: center; justify-content: space-between; }
  .tier-pills { display: flex; gap: 3px; flex-wrap: wrap; }
  .ns-select, .status-select {
    flex: 1 1 165px; width: 100%; min-width: 0; max-width: 100%;
    min-height: 24px; font-size: 11.5px; padding: 2px 8px;
  }
  .status-note {
    padding: 4px 7px; border-left: 2px solid var(--warn); background: var(--surface);
    border-radius: var(--radius-sm); color: var(--muted); line-height: 1.35;
  }
  .status-note.issue { border-left-color: var(--fail); color: var(--text); }
  .ref-list { overflow: auto; flex: 1; padding: 10px; display: flex; flex-direction: column; gap: 9px; min-width: 0; }
  .snip-card {
    border: 1px solid var(--line); border-radius: var(--radius);
    background: var(--bg); padding: 9px 11px; display: grid; grid-template-columns: minmax(0, 1fr); gap: 6px; min-width: 0;
  }
  .snip-head { display: flex; align-items: flex-start; justify-content: space-between; gap: 8px; flex-wrap: wrap; }
  .snip-title { font-size: 12px; color: var(--text); overflow-wrap: anywhere; flex: 1 1 140px; min-width: 0; }
  .snip-actions { display: flex; gap: 4px; flex: none; }
  .snip-meta { display: grid; gap: 3px; }
  .snip-tag { font-size: 10.5px; font-weight: 600; color: var(--muted); text-transform: uppercase; letter-spacing: .04em; }
  .snip-code {
    padding: 7px 9px; font-size: 11.5px; line-height: 1.45;
    white-space: pre-wrap; overflow-wrap: anywhere; overflow-x: hidden;
    background: var(--surface); border: 1px solid var(--line); border-radius: var(--radius-sm);
    margin: 0;
  }
  .snip-code code { background: transparent; padding: 0; border-radius: 0; font: inherit; color: inherit; }
  .wrap-row { flex-wrap: wrap; gap: 5px; align-items: center; }
  .sig-line { overflow-wrap: anywhere; }
  .api-doc { line-height: 1.4; }
  .param-list, .class-fields {
    display: grid; gap: 2px; padding: 5px 7px; min-width: 0; overflow-wrap: anywhere;
    background: var(--surface); border-radius: var(--radius-sm); border: 1px solid var(--line);
  }
  .ex-box { display: grid; gap: 5px; }
  .row.end { justify-content: flex-end; gap: 5px; }
  .between { justify-content: space-between; width: 100%; }
  .tiny { font-size: 11px; }
  .syn-type { color: var(--syn-global); }
  .syn-param { color: var(--syn-prop); }
  .left-align { text-align: left; justify-self: start; }
  .req-pill { color: var(--accent); border-color: var(--line2); }
  .ini-pill { color: var(--warn); border-color: var(--warn); }
  .mini-add {
    padding: 0 6px; min-height: 18px; font-size: 10.5px;
    border: 1px solid var(--accent); background: var(--sel); color: var(--text);
  }
  .load-more { width: 100%; }
  .guide-list { margin: 0; padding-left: 16px; display: grid; gap: 3px; line-height: 1.38; }
</style>
