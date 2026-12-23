// App-wide state, shared by every page (Svelte 5 runes).
import { LANGUAGES, setLanguage, t, tn } from "./i18n.svelte";
import { api, logEvent, pickFile, type CatalogInfo, type CheckReport, type Doctor, type Finding, type Inspection, type Plan, type PlayerAction, type PlayerOutcome, type PlayerStatus, type PlayerStep, type ScanResult, type ScriptDropPreview, type Settings } from "./api";

export type Page = "player" | "player-status" | "player-files" | "home" | "setup" | "start" | "scripter" | "uidesigner" | "inspector" | "map" | "check" | "ship" | "ids" | "log" | "lastrun" | "settings";

export interface PendingFlowSeed {
  kind: "give_item" | "teleport" | "event_trigger";
  label: string;
  itemRow?: number;
  x?: number;
  y?: number;
  z?: number;
  yaw_deg?: number;
  eventName?: string;
  eventSummary?: string;
}

export interface PendingTweakItemSeed {
  row: number;
  internal_name: string;
  display_name: string;
  max_stack: number;
  max_durability: number;
}

/** A feature card on the Map page: its findings, plus IDs added by hand. */
export interface UiFeature { name: string; core: boolean; findings: string[]; extra: string[] }

const folderName = (f: string) => f.split(/[\\/]/).filter(Boolean).pop() ?? "";

/** A mod name from its folder: "Owner__My-Mod@1a2b3c4", "My-Mod-main", "My Mod 1.2.6 - Source-cdal" become "My-Mod" / "My Mod". */
export function nameFromFolder(f: string): string {
  const raw = folderName(f);
  // Strip Studio work-copy suffix, GitHub archive suffixes, "- Source" / "- src", and trailing dotted version numbers.
  let n = raw
    .replace(/-cdal(?:-\d+)?$/i, "")
    .replace(/@[0-9a-f]{6,40}$/i, "")
    .replace(/-(main|master|HEAD|[0-9a-f]{40})$/i, "");
  for (let i = 0; i < 2; i++) {
    n = n
      .replace(/(?:\s*-\s*|\s+|_)(?:source|src)$/i, "")
      .replace(/(?:\s*-\s*|\s+|_)v?\d+\.\d+(?:\.\d+)*$/i, "");
  }
  if (n.includes("__")) n = n.split("__").pop() ?? n;
  return n.trim() || raw;
}

/** Where the maintainer's "Port my mod" and "Enroll a mod" forms are. */
export const PORT_FORM = "https://github.com/cdal-dev/CDAL/issues/new?template=port-my-mod.yml";
export const ENROLL_FORM = "https://github.com/cdal-dev/CDAL/issues/new?template=enroll-mod.yml";
export const UPDATES_DOC = "https://github.com/cdal-dev/CDAL/blob/main/docs/guides/GAME_UPDATES.md";
/** The CDAL Discord server, where #mod-status has the "Enroll my mod" form. */
export const DISCORD_INVITE = "https://discord.gg/Ucyp39ayUX";

/** The Hub: which mods work on the newest game version. */
export const HUB = "https://cdal-dev.github.io/status/mods.html";
/** The public CDAL repository, latest releases, and upstream Ultimate ASI Loader releases on GitHub. */
export const REPO_URL = "https://github.com/cdal-dev/CDAL";
export const RELEASES_URL = "https://github.com/cdal-dev/CDAL/releases/latest";
export const UAL_RELEASES_URL = "https://github.com/ThirteenAG/Ultimate-ASI-Loader/releases/latest";

/** The pages the player's side has. */
export const PLAYER_PAGES: Page[] = ["player", "player-status", "player-files", "lastrun", "settings"];
/** The pages basic mode shows in the sidebar. Advanced mode shows every page. */
export const BASIC_PAGES: Page[] = ["home", "map", "check", "ship", "scripter", "uidesigner", "lastrun"];

class Store {
  /** False until the saved settings are read. App shows no page before that: a page would use the game Steam finds
   *  instead of the folder the player chose, and saving a change would write over the saved settings. */
  ready = $state(false);
  page = $state<Page>("home");
  /** The player's page: the last status, whether one is being read, and the step of a running change. */
  player = $state<PlayerStatus | null>(null);
  playerChecking = $state(false);
  playerBusy = $state<PlayerStep | null>(null);
  /** Files left in bin64 after the most recent uninstall. */
  playerKept = $state<string[]>([]);
  /** Whether the player-facing Lua script approval dialog is open. */
  reviewModal = $state(false);
  /** True while Companion is approving one or more Changes-tier Lua scripts. */
  approvingScripts = $state(false);
  /** Pending BSX Lua script drop(s) awaiting confirmation in ScriptInstallModal. */
  scriptDrop = $state<ScriptDropPreview[] | null>(null);
  /** Whether the guided GitHub bug report dialog is open. */
  bugReportModal = $state(false);
  /** Relative folder inside bin64 currently open in the Files explorer. */
  filesRel = $state("");
  /** Incremented after script installs so the Files explorer refreshes immediately. */
  filesRevision = $state(0);
  private playerAt = 0;
  private playerRefreshTask: Promise<void> | null = null;
  private playerRefreshQueued = false;
  private playerRefreshQueuedFresh = false;
  /** Which way to port that Map's "Next: port it" opens on (Home's choice picks it). */
  portHow = $state<"ai" | "studio" | "ask">("ai");
  settings = $state<Settings>({ author: "", recent: [] });
  catalog = $state<CatalogInfo | null>(null);
  doctor = $state<Doctor | null>(null);
  doctorBusy = $state(false);
  private doctorAt = 0;

  /** The mod being worked on: its source folder and name. */
  project = $state<string | null>(null);
  modName = $state("");
  /** What Map's "Next: port it" just did, shown once at the top of Check. */
  portNote = $state<string | null>(null);
  /** The AI agent Studio started in its own "CDAL port" window, while Check follows the copy it works in. */
  agentWindow = $state<string | null>(null);
  scan = $state<ScanResult | null>(null);
  plan = $state<Plan | null>(null);
  /** The Map page's cards and findings, kept while the author visits other pages. */
  mapFeatures = $state<UiFeature[]>([]);
  mapFindings = $state<Finding[]>([]);
  /** For each other program the mod carries or loads (by file name): its source folder, or "" for none. */
  mapParts = $state<Record<string, string>>({});
  /** The last Check, for the sidebar and for coming back to the page. */
  check = $state<CheckReport | null>(null);
  checkFor = $state<string | null>(null);

  /** The Nexus page and Discord ID typed on Ship, kept between visits. */
  shipLinks = $state({ project: "", nexus: "", discord: "" });
  /** The last built mod (.asi) looked at, shown on Start. */
  inspection = $state<Inspection | null>(null);
  inspectBusy = $state(false);
  fetchBusy = $state(false);

  /** The ID browser's search, kept between visits. */
  idsQuery = $state("");
  /** An ID to show when the ID browser opens. */
  focusId = $state<number | null>(null);
  /** Set when Studio couldn't start properly; shown as a banner with what to do. */
  fatal = $state<string | null>(null);
  pendingFlowSeed = $state<PendingFlowSeed | null>(null);
  pendingTweakItemSeed = $state<PendingTweakItemSeed | null>(null);
  /** Installed BSX Lua script folder (and optional relative file) to open when switching to Lua Scripter. */
  pendingScriptOpen = $state<{ folder: string; file?: string } | null>(null);
  /** Mod folder or owner ID to open when switching to the standalone UI Designer page. */
  pendingUiDesignerMod = $state<string | null>(null);
  toasts = $state<{ id: number; text: string; kind: "ok" | "error" }[]>([]);

  /** Advanced mode shows every step, tool and detail; basic mode (the default) only the plain path. */
  get advanced(): boolean {
    return !!this.settings.advanced;
  }

  /** The player's side of the window. Opens in player view by default until the user switches to author tools. */
  get playerView(): boolean {
    return !this.directDesigner && this.settings.view !== "author";
  }

  // A direct launch opens the author tools for this session only.
  private directDesigner = $state(false);
  designerWorkspace = $state(false);
  async setPlayerView(on: boolean) {
    this.directDesigner = false;
    this.settings.view = on ? "player" : "author";
    this.page = on ? "player" : "home";
    await this.saveSettings();
    if (on) void this.refreshPlayer();
    else if (Date.now() - this.doctorAt > 15_000) void this.runDoctor();
  }

  openExternal(url: string) {
    void api.openUrl(url).catch((e) => this.toast(String(e), "error"));
  }

  /** Opens the in-app Files explorer at a relative folder inside bin64 (e.g. "", "CDAL", "BSX/scripts"). */
  openFiles(rel = "") {
    this.filesRel = rel;
    this.page = "player-files";
  }

  /** Inspects one or more dropped .zip files or folders for BSX Lua scripts and opens the install confirmation modal. */
  async openScriptDrop(paths: string[]) {
    if (!paths.length) return;
    if (this.playerBusy) {
      this.toast(t("Companion is still installing or removing CDAL. Wait until that is done."), "error");
      return;
    }
    const game = this.player?.local?.bin64 ?? this.game;
    if (!game) {
      this.toast(t("Choose your game folder on Home first."), "error");
      return;
    }
    const previews: ScriptDropPreview[] = [];
    const seenIds = new Set<string>();
    const errors: string[] = [];
    for (const p of paths) {
      try {
        const res = await api.scripterInspectDrop(p, game);
        const dup = res.scripts.find((sc) => seenIds.has(sc.script_id.toLowerCase()));
        if (dup) {
          errors.push(t("Skipped duplicate script {id} in the same drop.", { id: dup.script_id }));
          continue;
        }
        for (const sc of res.scripts) seenIds.add(sc.script_id.toLowerCase());
        if (res.scripts.length) previews.push(res);
      } catch (e) {
        errors.push(e instanceof Error ? e.message : String(e));
      }
    }
    if (previews.length) {
      this.scriptDrop = previews;
      if (errors.length) this.toast(errors[0], "error");
    } else if (errors.length) {
      this.toast(errors[0], "error");
    }
  }

  /** Opens a file picker to install a BSX Lua script .zip archive via the same confirmation dialog. */
  async pickScriptZip() {
    const zip = await pickFile(t("Choose a BSX Lua script (.zip)"), ["zip"]);
    if (zip) await this.openScriptDrop([zip]);
  }

  /** Opens a BSX Lua script folder (and optional file inside it) directly in Mod author tools -> Lua Scripter. */
  async openInScripter(folder: string, file?: string) {
    this.pendingScriptOpen = { folder, file };
    this.settings.view = "author";
    this.page = "scripter";
    await this.saveSettings();
  }

  /** Runs a player install/update/repair/uninstall/auto-update action and toasts the outcome unless `done` is null. */
  async runPlayerAction(action: PlayerAction, done: string | null): Promise<PlayerOutcome | null> {
    this.playerKept = [];
    const o = await this.runPlayer(action);
    if (!o) return null;
    if (o.code === 0) {
      this.playerKept = o.kept;
      if (done !== null) {
        const none = t("Everything was already up to date.");
        this.toast(o.status === "up-to-date" ? none : o.data_pending ? t("Done. CDAL's data for your game version isn't out yet.") : done);
      }
      return o;
    }
    const data = o.reason.startsWith("data-");
    this.toast(
      o.reason === "game-running" ? t("Close the game first, then try again.")
        : o.reason === "bad-download" ? t("A downloaded file was damaged, so Companion didn't use it. Try again.")
          : o.reason === "no-window-failed" ? t("Windows couldn't run the check without a window. Your Windows may be too old for it, or your antivirus blocked it. Nothing was changed.")
            : data ? t("CDAL's data for your game version isn't out yet. Nothing was changed.")
            : o.message || o.reason || o.status,
      "error",
    );
    return null;
  }

  async setOverlay(on: boolean) {
    const game = this.player?.local?.bin64;
    if (!game) return;
    try {
      await api.bsxConfigSet(game, [["Overlay.Enabled", on ? "1" : "0"]]);
    } catch (e) {
      this.toast(String(e), "error");
    }
    await this.refreshPlayer();
  }

  /** Approves every pending Changes-tier Lua script (never Native-tier). */
  async approveAllChangesScripts(): Promise<number> {
    const bin64 = this.player?.local?.bin64;
    if (!bin64 || this.approvingScripts) return 0;
    const pending = (this.player?.local?.mods ?? []).filter(
      (m) => m.needs_approval && !m.needs_bsx && !m.needs_native_approval && !!m.script_id,
    );
    if (!pending.length) return 0;
    this.approvingScripts = true;
    let allowed = 0;
    let restart = false;
    let lastName = "";
    const errors: string[] = [];
    try {
      for (const m of pending) {
        if (!m.script_id) continue;
        try {
          const res = await api.scripterApproveWithCaps(bin64, m.script_id);
          allowed += 1;
          lastName = m.name;
          if (res.restart_required) restart = true;
        } catch (e) {
          errors.push(e instanceof Error ? e.message : String(e));
        }
      }
      if (allowed > 0) {
        this.filesRevision += 1;
        await this.refreshPlayer();
        if (allowed === 1) {
          this.toast(
            restart
              ? t("{name} is allowed. Restart the game if it is running so the new settings apply.", { name: lastName })
              : t("{name} is allowed.", { name: lastName }),
          );
        } else {
          this.toast(
            restart
              ? tn("Allowed {n} Lua mods. Restart the game if it is running so the new settings apply.", allowed)
              : tn("Allowed {n} Lua mods.", allowed),
          );
        }
      }
      if (errors.length) this.toast(errors[0], "error");
      return allowed;
    } finally {
      this.approvingScripts = false;
    }
  }

  /** Reads the player's status again. `fresh` also asks the Hub and GitHub again instead of using an answer from the last minutes. */
  async refreshPlayer(fresh = false): Promise<void> {
    if (this.playerBusy) return;
    if (this.playerRefreshTask) {
      this.playerRefreshQueued = true;
      if (fresh) this.playerRefreshQueuedFresh = true;
      await this.playerRefreshTask;
      return;
    }
    this.playerRefreshTask = (async () => {
      let nextFresh = fresh;
      do {
        this.playerRefreshQueued = false;
        this.playerRefreshQueuedFresh = false;
        this.playerChecking = true;
        this.playerAt = Date.now();
        const game = this.settings.game ?? null;
        try {
          const status = await api.playerStatus(game, nextFresh);
          // Another folder was chosen meanwhile: this answer is about the old one, so ask again.
          if ((this.settings.game ?? null) === game) this.player = status;
          else this.playerRefreshQueued = true;
        } catch (e) {
          this.toast(String(e), "error");
        } finally {
          this.playerChecking = false;
        }
        nextFresh = this.playerRefreshQueuedFresh;
      } while (this.playerRefreshQueued && !this.playerBusy);
    })().finally(() => {
      this.playerRefreshTask = null;
    });
    await this.playerRefreshTask;
  }

  /** Switches to another game folder; null goes back to the one Steam finds. Every page changes the folder here. */
  async useGame(folder: string | null) {
    this.settings.game = folder;
    // What is known about the old folder goes now, so nothing can still act on it.
    this.player = null;
    this.doctor = null;
    await this.saveSettings();
    if (!this.playerView) await this.runDoctor();
    await this.refreshPlayer();
  }

  /** Installs, updates, repairs or removes. Null when it gave no result, after saying why. */
  async runPlayer(action: PlayerAction): Promise<PlayerOutcome | null> {
    const game = this.player?.local?.bin64;
    if (!game || this.playerBusy) return null;
    this.playerBusy = { step: "", detail: "" };
    try {
      return await api.playerRun(game, action, (s) => { if (this.playerBusy) this.playerBusy = s; });
    } catch (e) {
      this.toast(e instanceof Error ? e.message : String(e), "error");
      return null;
    } finally {
      this.playerBusy = null;
      await this.refreshPlayer();
      if (!this.playerView) void this.runDoctor();
    }
  }

  async addLoader(silent = false): Promise<boolean> {
    const game = this.player?.local?.bin64;
    if (!game || this.playerBusy) return false;
    this.playerBusy = { step: "loader", detail: "" };
    try {
      await api.playerLoader(game);
      if (!silent) this.toast(t("The ASI loader is in your game."));
      return true;
    } catch (e) {
      this.toast(e instanceof Error ? e.message : String(e), "error");
      return false;
    } finally {
      this.playerBusy = null;
      await this.refreshPlayer();
      if (!this.playerView) void this.runDoctor();
    }
  }

  async launchGame() {
    try {
      await api.launchGame();
      this.toast(t("Launching Crimson Desert via Steam…"));
    } catch (e) {
      this.toast(String(e), "error");
    }
  }

  async setAdvanced(on: boolean) {
    this.settings.advanced = on;
    await this.saveSettings();
    logEvent("info", `advanced mode ${on ? "on" : "off"}`);
    // A page basic mode doesn't list goes back to Home, so the sidebar always shows where you are.
    if (!on && !BASIC_PAGES.includes(this.page) && this.page !== "settings") this.page = "home";
  }

  get game(): string | null {
    return this.player?.local?.bin64 ?? this.doctor?.game?.bin64 ?? this.settings.game ?? null;
  }

  get uiScale(): number {
    const raw = this.settings.ui_scale ?? 100;
    return Math.max(75, Math.min(125, Math.round(raw)));
  }

  get editorFontSize(): number {
    const raw = this.settings.editor_font_size ?? 12;
    return Math.max(9, Math.min(22, Math.round(raw)));
  }

  get outputHeight(): number {
    const raw = this.settings.output_height ?? 220;
    return Math.max(120, Math.min(640, Math.round(raw)));
  }

  get scripterSidebarWidth(): number {
    const raw = this.settings.scripter_sidebar_width ?? 290;
    return Math.max(220, Math.min(640, Math.round(raw)));
  }

  async init() {
    try {
      const s = await api.settingsGet();
      const { notice, ...rest } = s;
      this.settings = { ...rest, author: rest.author ?? "", recent: rest.recent ?? [] };
      if (notice) this.toast(notice, "error");
    } catch (e) {
      this.toast(t("Couldn't read Studio's settings, so it starts fresh: {error}", { error: String(e) }), "error");
    }
    this.directDesigner = await api.bsxDesignerLaunch().catch(()=>false);
    if (this.playerView) this.page = "player";
    if (this.settings.language && !LANGUAGES.includes(this.settings.language)) {
      this.settings.language = null;
      void this.saveSettings();
    }
    setLanguage(this.settings.language);
    this.applyTheme();
    this.applyDisplay();
    this.ready = true;
    try {
      this.catalog = await api.catalogInfo();
    } catch (e) {
      this.fatal = t("Studio couldn't read its ID catalog: {error}", { error: String(e) });
      logEvent("error", this.fatal);
      return;
    }
    if (this.directDesigner) {
      this.designerWorkspace = true;
      this.pendingUiDesignerMod = "@standalone";
      this.page = "uidesigner";
      return;
    }
    // Pick up where the author left off: the last mod opens again (quietly skipped if it's gone).
    const last = this.settings.recent[0];
    if (last) await this.openProject(last, undefined, true);
    if (this.playerView) {
      await this.refreshPlayer();
    } else {
      await this.runDoctor();
    }
    void this.updateIds(true);
    // Basic mode always opens on Home, which shows set-up problems at the top. Advanced mode keeps the
    // old order: Set up on a first start or when something is missing, otherwise Start.
    if (this.playerView) {
      if (!PLAYER_PAGES.includes(this.page)) this.page = "player";
    } else if (!this.advanced) this.page = "home";
    else this.page = this.settings.recent.length && !this.doctor?.checks.some((c) => c.state === "fail") ? "start" : "setup";
  }

  async saveSettings() {
    try {
      await api.settingsSet($state.snapshot(this.settings));
    } catch (e) {
      this.toast(String(e), "error");
    }
  }

  applyTheme() {
    const t = this.settings.theme;
    if (t === "light" || t === "dark") document.documentElement.dataset.theme = t;
    else delete document.documentElement.dataset.theme;
  }

  applyDisplay() {
    document.documentElement.style.zoom = `${this.uiScale}%`;
    document.documentElement.style.setProperty("--editor-font-size", `${this.editorFontSize}px`);
  }

  async setUiScale(pct: number) {
    const next = Math.max(75, Math.min(125, Math.round(pct)));
    this.settings.ui_scale = next === 100 ? null : next;
    this.applyDisplay();
    await this.saveSettings();
  }

  async setEditorFontSize(px: number) {
    const next = Math.max(9, Math.min(22, Math.round(px)));
    this.settings.editor_font_size = next === 12 ? null : next;
    this.applyDisplay();
    await this.saveSettings();
  }

  async setOutputHeight(px: number) {
    const next = Math.max(120, Math.min(640, Math.round(px)));
    this.settings.output_height = next === 220 ? null : next;
    await this.saveSettings();
  }

  async setScripterSidebarWidth(px: number) {
    const next = Math.max(220, Math.min(640, Math.round(px)));
    this.settings.scripter_sidebar_width = next === 290 ? null : next;
    await this.saveSettings();
  }

  async runDoctor() {
    if (this.doctorBusy) return;
    this.doctorBusy = true;
    this.doctorAt = Date.now();
    try {
      let game: string | null;
      do {
        game = this.settings.game ?? null;
        const doctor = await api.doctor(game, this.settings.sdk ?? null);
        if ((this.settings.game ?? null) === game) this.doctor = doctor;
      } while ((this.settings.game ?? null) !== game);
      // The check may have switched to the SDK's newer ID list.
      this.catalog = await api.catalogInfo();
    } catch (e) {
      this.toast(String(e), "error");
    } finally {
      this.doctorBusy = false;
    }
  }

  /** Gets the newest ID list from CDAL's data releases on GitHub. `daily`: at most once a day, quietly
   *  (a failure only goes to the log, and only a new list is mentioned). */
  async updateIds(daily = false): Promise<boolean> {
    const now = Math.floor(Date.now() / 1000);
    if (daily && now - (this.settings.ids_checked ?? 0) < 86_400) return false;
    try {
      const r = await api.catalogUpdate();
      this.settings.ids_checked = now;
      if (r.adopted) {
        this.catalog = r.info;
        this.settings.catalog = r.path;
      }
      await this.saveSettings();
      if (r.adopted && (r.downloaded || !daily)) {
        this.toast(t("Studio's ID list is up to date: {n} IDs, newest game build {build}.", { n: r.info.count, build: r.info.latest ?? "" }));
        if (r.downloaded) void this.runDoctor();
      } else if (!daily) {
        this.toast(t("Studio already has a newer ID list than CDAL's newest data release (from your SDK or a folder you loaded)."));
      }
      return r.adopted;
    } catch (e) {
      if (daily) logEvent("warn", `ID list update: ${String(e)}`);
      else this.toast(String(e), "error");
      return false;
    }
  }

  /** Checks the set-up again when the user comes back to the window (they may have installed something),
   *  without running Author-only doctor checks while on the Player view. */
  refreshOnReturn() {
    if (this.playerView) {
      if (Date.now() - this.playerAt > 5_000) void this.refreshPlayer();
    } else if (Date.now() - this.doctorAt > 15_000) {
      void this.runDoctor();
    }
  }

  /** Opens a mod's folder. A folder that's gone is taken out of Recent, with a message. */
  async openProject(folder: string, name?: string, quiet = false): Promise<boolean> {
    let kind = "none";
    try {
      kind = await api.pathKind(folder);
    } catch {
      /* treated as missing */
    }
    if (kind !== "dir") {
      if (quiet) return false;
      this.settings.recent = this.settings.recent.filter((r) => r !== folder);
      await this.saveSettings();
      this.toast(kind === "file" ? t("{folder} is a file. Choose the folder with the mod's source.", { folder }) : t("{folder} isn't there any more (moved or deleted?). It's been taken out of Recent.", { folder }), "error");
      return false;
    }
    // A download that unzipped into a folder holding just one more folder: open the inner one.
    try {
      const inner = await api.sourceRoot(folder);
      if (inner && inner !== folder) {
        logEvent("info", `${folder} only holds ${inner}; opening that`);
        this.settings.recent = this.settings.recent.filter((r) => r !== folder);
        folder = inner;
      }
    } catch {
      /* keep the folder as chosen */
    }
    const same = folder === this.project;
    if (!same) {
      this.scan = null;
      this.plan = null;
      this.mapFeatures = [];
      this.mapFindings = [];
      this.mapParts = {};
      this.check = null;
      this.checkFor = null;
      this.agentWindow = null;
    }
    this.project = folder;
    this.modName = name ?? (same && this.modName ? this.modName : nameFromFolder(folder));
    this.settings.recent = [folder, ...this.settings.recent.filter((r) => r !== folder)].slice(0, 8);
    await this.saveSettings();
    logEvent("info", `opened ${folder}`);
    return true;
  }

  /** Opens a mod to port and goes to Map, where the scan starts by itself. */
  async port(folder: string) {
    if (await this.openProject(folder)) this.page = "map";
  }

  /** Reads a built mod (.asi or .dll) and shows what it uses on Start. */
  async inspect(path: string) {
    this.page = "start";
    this.inspectBusy = true;
    try {
      this.inspection = await api.inspectBinary(path);
    } catch (e) {
      this.toast(String(e), "error");
    } finally {
      this.inspectBusy = false;
    }
  }

  /** Downloads a mod's source from GitHub and opens it on Map. */
  async fetchAndPort(url: string) {
    if (this.fetchBusy) return;
    this.fetchBusy = true;
    try {
      const folder = await api.fetchSource(url);
      this.toast(t("Downloaded the source to {folder}", { folder }));
      await this.port(folder);
    } catch (e) {
      this.toast(String(e), "error");
    } finally {
      this.fetchBusy = false;
    }
  }

  showId(id: number) {
    this.focusId = id;
    this.page = "ids";
  }

  toast(text: string, kind: "ok" | "error" = "ok") {
    text = text.replace(/^Error: /, "");
    if (kind === "error") logEvent("warn", `shown to the user: ${text}`);
    // The same message twice in a row (a repeated click) shows once.
    if (this.toasts.some((t) => t.text === text)) return;
    const id = Date.now() + Math.random();
    this.toasts = [...this.toasts.slice(-3), { id, text, kind }];
    // Long messages stay longer: about the time it takes to read them, up to 25 seconds.
    const read = Math.min(25_000, 2_000 + text.length * 45);
    setTimeout(() => this.dismiss(id), Math.max(kind === "error" ? 9000 : 3500, read));
  }

  dismiss(id: number) {
    this.toasts = this.toasts.filter((t) => t.id !== id);
  }
}

export const store = new Store();
