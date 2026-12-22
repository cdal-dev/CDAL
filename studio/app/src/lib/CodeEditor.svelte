<script lang="ts">
  import { onDestroy, onMount } from "svelte";
  import { Compartment, EditorState, StateField, type Extension } from "@codemirror/state";
  import {
    EditorView,
    drawSelection,
    highlightActiveLine,
    highlightActiveLineGutter,
    hoverTooltip,
    keymap,
    lineNumbers,
    rectangularSelection,
    showTooltip,
    tooltips,
    type Tooltip,
    type ViewUpdate,
  } from "@codemirror/view";
  import {
    HighlightStyle,
    StreamLanguage,
    bracketMatching,
    foldGutter,
    foldKeymap,
    indentOnInput,
    indentUnit,
    syntaxHighlighting,
  } from "@codemirror/language";
  import { lua } from "@codemirror/legacy-modes/mode/lua";
  import { properties } from "@codemirror/legacy-modes/mode/properties";
  import { json, jsonParseLinter } from "@codemirror/lang-json";
  import {
    defaultKeymap,
    history,
    historyKeymap,
    indentWithTab,
    toggleComment,
  } from "@codemirror/commands";
  import {
    gotoLine,
    highlightSelectionMatches,
    search,
    searchKeymap,
  } from "@codemirror/search";
  import {
    autocompletion,
    closeBrackets,
    closeBracketsKeymap,
    completionKeymap,
    startCompletion,
    type Completion,
    type CompletionContext,
    type CompletionResult,
  } from "@codemirror/autocomplete";
  import { lintGutter, linter, setDiagnostics, type Diagnostic } from "@codemirror/lint";
  import { tags } from "@lezer/highlight";
  import { api, inTauri } from "./api";
  import { BSX_API_CATALOG, type BsxApiEntry, type BsxEventEntry } from "./bsx_api_catalog";
  import { collectClassFields, collectTypeInfos } from "./api_helpers";
  import {
    detectCdalIdContext,
    getCompletions,
    getSignatureHelp,
    lookupApiFunction,
    type BsxCompletion,
  } from "./bsx_completions";
  import { store } from "./store.svelte";

  export interface EditorDiagnostic {
    line: number;
    col?: number;
    message: string;
    severity: "error" | "warning" | "info";
  }

  let {
    value = "",
    docKey = "main.lua",
    rel = "main.lua",
    fontSize = 12,
    diagnostics = [],
    onchange,
    onSave,
    onCursorChange,
    onFontZoom,
  }: {
    value: string;
    docKey?: string;
    rel?: string;
    fontSize?: number;
    diagnostics?: EditorDiagnostic[];
    onchange?: (next: string) => void;
    onSave?: () => void;
    onCursorChange?: (line: number, col: number) => void;
    onFontZoom?: (delta: number) => void;
  } = $props();

  let host: HTMLDivElement | null = null;
  let tooltipPortal: HTMLDivElement | null = null;
  let view: EditorView | null = null;
  let currentDocKey = "";
  let ignoreExternalSync = false;

  interface RichCompletion extends Completion {
    bsxMeta?: BsxCompletion;
    cdalMeta?: {
      id: number;
      name: string;
      kind: string;
      status: string;
      area: string;
      summary: string;
    };
  }

  const langCompartment = new Compartment();
  const lintCompartment = new Compartment();
  const themeCompartment = new Compartment();

  const FN_BY_NAME = new Map<string, BsxApiEntry>();
  for (const fn of BSX_API_CATALOG.functions) {
    if (!FN_BY_NAME.has(fn.name)) FN_BY_NAME.set(fn.name, fn);
  }
  const EVENT_BY_NAME = new Map<string, BsxEventEntry>(
    BSX_API_CATALOG.events.map((ev) => [ev.name, ev]),
  );

  const studioHighlight = HighlightStyle.define([
    { tag: tags.keyword, color: "var(--syn-kw)", fontWeight: "600" },
    { tag: [tags.bool, tags.null, tags.atom], color: "var(--syn-const)" },
    { tag: tags.number, color: "var(--syn-num)" },
    { tag: [tags.string, tags.special(tags.string)], color: "var(--syn-str)" },
    { tag: [tags.comment, tags.lineComment, tags.blockComment], color: "var(--syn-com)", fontStyle: "italic" },
    { tag: [tags.function(tags.variableName), tags.function(tags.propertyName)], color: "var(--syn-fn)" },
    { tag: [tags.standard(tags.variableName), tags.variableName], color: "var(--text)" },
    { tag: tags.propertyName, color: "var(--syn-prop)" },
    { tag: tags.operator, color: "var(--syn-op)" },
  ]);

  function makeTheme(px: number): Extension {
    return EditorView.theme({
      "&.cm-editor": {
        height: "100%",
        backgroundColor: "var(--bg)",
        color: "var(--text)",
        fontFamily: "var(--mono)",
        fontSize: `${px}px`,
      },
      ".cm-scroller": {
        fontFamily: "var(--mono)",
        lineHeight: "1.55",
        overflow: "auto",
      },
      ".cm-content": {
        padding: "10px 0",
        caretColor: "var(--accent)",
      },
      ".cm-cursor, .cm-dropCursor": {
        borderLeftColor: "var(--accent)",
        borderLeftWidth: "2px",
      },
      "&.cm-focused .cm-selectionBackground, .cm-selectionBackground, ::selection": {
        backgroundColor: "var(--sel)",
      },
      ".cm-activeLine": {
        backgroundColor: "var(--syn-active)",
      },
      ".cm-gutters": {
        backgroundColor: "var(--side)",
        color: "var(--faint)",
        borderRight: "1px solid var(--line)",
        fontSize: `${Math.max(10, px - 1)}px`,
      },
      ".cm-activeLineGutter": {
        backgroundColor: "var(--sel)",
        color: "var(--text)",
      },
      ".cm-matchingBracket": {
        backgroundColor: "var(--sel)",
        outline: "1px solid var(--line2)",
      },
      ".cm-tooltip": {
        backgroundColor: "var(--side)",
        color: "var(--text)",
        border: "1px solid var(--line2)",
        borderRadius: "6px",
        boxShadow: "0 10px 28px rgba(0, 0, 0, 0.34)",
        fontFamily: "var(--font)",
        fontSize: "12px",
        pointerEvents: "auto",
        zIndex: "60",
      },
      ".cm-tooltip.cm-tooltip-below": {
        marginTop: "6px",
      },
      ".cm-tooltip.cm-tooltip-above": {
        marginBottom: "6px",
      },
      ".cm-tooltip-autocomplete": {
        overflow: "visible",
      },
      ".cm-tooltip-autocomplete > ul": {
        fontFamily: "var(--mono)",
        fontSize: "12px",
        padding: "4px",
        maxHeight: "290px",
        minWidth: "min(300px, 85vw)",
        maxWidth: "min(560px, 92vw)",
        overflowY: "auto",
      },
      ".cm-tooltip-autocomplete > ul > li": {
        display: "flex",
        alignItems: "center",
        gap: "6px",
        padding: "4px 8px",
        borderRadius: "4px",
        borderLeft: "2px solid transparent",
        lineHeight: "1.35",
      },
      ".cm-tooltip.cm-tooltip-autocomplete > ul > li[aria-selected]": {
        backgroundColor: "var(--sel)",
        color: "var(--text)",
        borderLeftColor: "var(--accent)",
      },
      ".cm-completionIcon": {
        boxSizing: "border-box",
        width: "18px",
        height: "18px",
        minWidth: "18px",
        borderRadius: "4px",
        display: "inline-flex",
        alignItems: "center",
        justifyContent: "center",
        fontSize: "10.5px",
        fontWeight: "700",
        fontFamily: "var(--mono)",
        padding: "0",
        marginRight: "2px",
        opacity: "1",
        textAlign: "center",
      },
      ".cm-completionIcon-function": {
        color: "var(--syn-fn)",
        backgroundColor: "rgba(181, 137, 0, 0.16)",
      },
      ".cm-completionIcon-function::after": { content: '"f"' },
      ".cm-completionIcon-property": {
        color: "var(--syn-prop)",
        backgroundColor: "rgba(0, 112, 193, 0.15)",
      },
      ".cm-completionIcon-property::after": { content: '"p"' },
      ".cm-completionIcon-enum": {
        color: "var(--syn-kw)",
        backgroundColor: "rgba(175, 0, 219, 0.14)",
      },
      ".cm-completionIcon-enum::after": { content: '"e"' },
      ".cm-completionIcon-variable": {
        color: "var(--syn-global)",
        backgroundColor: "rgba(78, 201, 176, 0.16)",
      },
      ".cm-completionIcon-variable::after": { content: '"v"' },
      ".cm-completionIcon-constant": {
        color: "var(--syn-const)",
        backgroundColor: "rgba(86, 156, 214, 0.16)",
      },
      ".cm-completionIcon-constant::after": { content: '"#"' },
      ".cm-completionIcon-keyword": {
        color: "var(--syn-kw)",
        backgroundColor: "rgba(175, 0, 219, 0.14)",
      },
      ".cm-completionIcon-keyword::after": { content: '"k"' },
      ".cm-completionLabel": {
        color: "var(--text)",
        fontWeight: "500",
        whiteSpace: "nowrap",
      },
      ".cm-completionMatchedText": {
        color: "var(--accent)",
        fontWeight: "700",
        textDecoration: "none",
      },
      ".cm-completionDetail": {
        color: "var(--muted)",
        fontStyle: "normal",
        fontSize: "11px",
        marginLeft: "2px",
        opacity: "0.78",
        overflow: "hidden",
        textOverflow: "ellipsis",
        whiteSpace: "nowrap",
        minWidth: "0",
      },
      ".cm-ac-meta": {
        marginLeft: "auto",
        paddingLeft: "10px",
        display: "inline-flex",
        alignItems: "center",
        gap: "5px",
        flexShrink: "0",
      },
      ".cm-ac-ret": {
        color: "var(--syn-global)",
        fontSize: "11px",
        fontFamily: "var(--mono)",
        whiteSpace: "nowrap",
      },
      ".cm-ac-tier": {
        fontSize: "10px",
        fontFamily: "var(--font)",
        fontWeight: "600",
        padding: "0 5px",
        borderRadius: "3px",
        lineHeight: "15px",
      },
      ".cm-ac-tier-changes": {
        color: "var(--warn)",
        border: "1px solid var(--warn)",
        backgroundColor: "rgba(217, 169, 43, 0.12)",
      },
      ".cm-ac-tier-native": {
        color: "var(--fail)",
        border: "1px solid var(--fail)",
        backgroundColor: "rgba(240, 122, 106, 0.14)",
      },
      ".cm-tooltip-autocomplete > .cm-completionInfo": {
        whiteSpace: "normal",
        padding: "10px 12px",
        minWidth: "min(240px, 85vw)",
        maxWidth: "min(380px, 90vw)",
        maxHeight: "340px",
        overflowY: "auto",
        backgroundColor: "var(--side)",
        border: "1px solid var(--line2)",
        borderRadius: "6px",
        boxShadow: "0 10px 28px rgba(0, 0, 0, 0.34)",
        marginLeft: "6px",
      },
      ".cm-tooltip-autocomplete > .cm-completionInfo.cm-completionInfo-left": {
        marginLeft: "0",
        marginRight: "6px",
      },
      ".cm-tooltip-autocomplete > .cm-completionInfo.cm-completionInfo-right-narrow, .cm-tooltip-autocomplete > .cm-completionInfo.cm-completionInfo-left-narrow": {
        marginLeft: "0",
        marginRight: "0",
        marginTop: "6px",
      },
      ".cm-doc-card": {
        display: "grid",
        gap: "7px",
        fontSize: "12px",
        lineHeight: "1.45",
      },
      ".cm-doc-head": {
        display: "flex",
        alignItems: "center",
        flexWrap: "wrap",
        gap: "5px",
      },
      ".cm-doc-pill": {
        fontSize: "10.5px",
        fontWeight: "600",
        padding: "1px 6px",
        borderRadius: "3px",
        border: "1px solid var(--line2)",
        backgroundColor: "var(--surface)",
        color: "var(--muted)",
      },
      ".cm-doc-pill-safe": {
        color: "var(--ok)",
        borderColor: "var(--ok)",
        backgroundColor: "rgba(108, 192, 138, 0.10)",
      },
      ".cm-doc-pill-changes": {
        color: "var(--warn)",
        borderColor: "var(--warn)",
        backgroundColor: "rgba(217, 169, 43, 0.12)",
      },
      ".cm-doc-pill-native": {
        color: "var(--fail)",
        borderColor: "var(--fail)",
        backgroundColor: "rgba(240, 122, 106, 0.14)",
      },
      ".cm-doc-sig": {
        fontFamily: "var(--mono)",
        fontSize: "11.5px",
        padding: "5px 8px",
        borderRadius: "4px",
        backgroundColor: "var(--surface)",
        border: "1px solid var(--line)",
        overflowWrap: "anywhere",
      },
      ".cm-doc-desc": {
        color: "var(--text)",
      },
      ".cm-doc-sec": {
        display: "grid",
        gap: "3px",
        paddingTop: "5px",
        borderTop: "1px solid var(--line)",
      },
      ".cm-doc-sec-title": {
        fontSize: "10.5px",
        fontWeight: "700",
        textTransform: "uppercase",
        letterSpacing: "0.04em",
        color: "var(--muted)",
      },
      ".cm-doc-row": {
        fontSize: "11.5px",
        lineHeight: "1.4",
      },
      ".cm-panels": {
        backgroundColor: "var(--side)",
        color: "var(--text)",
        borderTop: "1px solid var(--line)",
        borderBottom: "1px solid var(--line)",
      },
      ".cm-panels input, .cm-panels button": {
        fontFamily: "var(--font)",
        fontSize: "12px",
      },
    });
  }

  function languageFor(pathRel: string): Extension {
    const low = pathRel.toLowerCase();
    if (low.endsWith(".lua")) {
      return [
        StreamLanguage.define(lua),
        EditorState.languageData.of(() => [{ commentTokens: { line: "--" } }]),
      ];
    }
    if (low.endsWith(".json")) {
      return [json()];
    }
    if (low.endsWith(".ini") || low.endsWith(".cfg")) {
      return [
        StreamLanguage.define(properties),
        EditorState.languageData.of(() => [{ commentTokens: { line: ";" } }]),
      ];
    }
    return [];
  }

  function linterFor(pathRel: string): Extension {
    const low = pathRel.toLowerCase();
    if (low.endsWith(".json")) {
      return linter(jsonParseLinter(), { delay: 300 });
    }
    return [];
  }

  function appendColoredSpan(parent: HTMLElement, text: string, color: string, bold = false) {
    const s = document.createElement("span");
    s.textContent = text;
    s.style.color = color;
    if (bold) s.style.fontWeight = "600";
    parent.appendChild(s);
    return s;
  }

  function buildCompletionInfoDom(item: BsxCompletion): HTMLElement {
    const card = document.createElement("div");
    card.className = "cm-doc-card";

    const head = document.createElement("div");
    head.className = "cm-doc-head";
    const kindLabels: Record<BsxCompletion["kind"], string> = {
      fn: "Function",
      prop: "Property",
      event: "Event",
      var: "Local",
      enum: "Constant",
    };
    const kPill = document.createElement("span");
    kPill.className = "cm-doc-pill";
    kPill.textContent = kindLabels[item.kind] ?? "Symbol";
    head.appendChild(kPill);

    if (item.category) {
      const cPill = document.createElement("span");
      cPill.className = "cm-doc-pill";
      cPill.style.fontFamily = "var(--mono)";
      cPill.textContent = item.category;
      head.appendChild(cPill);
    }

    if (item.tier) {
      const tPill = document.createElement("span");
      tPill.className = `cm-doc-pill cm-doc-pill-${item.tier}`;
      tPill.textContent =
        item.tier === "native" ? "Native" : item.tier === "changes" ? "Changes" : "Safe";
      head.appendChild(tPill);
    }
    const apiStatus = item.status ?? item.entry?.status;
    const apiNote = item.statusNote ?? item.entry?.statusNote ?? "";
    if (apiStatus) {
      const sPill = document.createElement("span");
      sPill.className =
        apiStatus === "known_issue"
          ? "cm-doc-pill cm-doc-pill-native"
          : "cm-doc-pill cm-doc-pill-changes";
      sPill.textContent = apiStatus === "known_issue" ? "Known issue" : "Preview";
      head.appendChild(sPill);
    }
    const req = item.entry?.requires;
    if (req) {
      const aPill = document.createElement("span");
      aPill.className = "cm-doc-pill";
      aPill.style.fontFamily = "var(--mono)";
      aPill.textContent = `API ${req.minApi}+`;
      head.appendChild(aPill);
      for (const u of req.uses) {
        const uPill = document.createElement("span");
        uPill.className = "cm-doc-pill";
        uPill.style.fontFamily = "var(--mono)";
        uPill.style.color = "var(--accent)";
        uPill.textContent = `uses:${u}`;
        head.appendChild(uPill);
      }
      for (const iniFlag of req.ini) {
        const iPill = document.createElement("span");
        iPill.className = "cm-doc-pill cm-doc-pill-changes";
        iPill.style.fontFamily = "var(--mono)";
        iPill.textContent = iniFlag;
        head.appendChild(iPill);
      }
    }
    card.appendChild(head);

    const sig = document.createElement("div");
    sig.className = "cm-doc-sig";
    appendColoredSpan(
      sig,
      item.label,
      item.kind === "fn" ? "var(--syn-fn)" : item.kind === "prop" ? "var(--syn-prop)" : item.kind === "event" ? "var(--syn-kw)" : "var(--syn-global)",
      true,
    );
    if (item.entry) {
      sig.appendChild(document.createTextNode("("));
      item.entry.params.forEach((p, idx) => {
        if (idx > 0) sig.appendChild(document.createTextNode(", "));
        appendColoredSpan(sig, p.name, "var(--text)");
        appendColoredSpan(sig, ": ", "var(--muted)");
        appendColoredSpan(sig, p.type, "var(--syn-global)");
      });
      sig.appendChild(document.createTextNode(")"));
      if (item.entry.returns.length) {
        appendColoredSpan(sig, " -> ", "var(--muted)");
        appendColoredSpan(
          sig,
          item.entry.returns.map((r) => (r.name ? `${r.name}: ${r.type}` : r.type)).join(", "),
          "var(--syn-global)",
        );
      }
    } else if (item.paramsText) {
      appendColoredSpan(sig, ` ${item.paramsText}`, "var(--text)");
      if (item.returnType) {
        appendColoredSpan(sig, ` -> ${item.returnType}`, "var(--syn-global)");
      }
    } else if (item.returnType) {
      appendColoredSpan(sig, `: ${item.returnType}`, "var(--syn-global)");
    }
    card.appendChild(sig);

    if (item.doc) {
      const desc = document.createElement("div");
      desc.className = "cm-doc-desc";
      desc.textContent = item.doc;
      card.appendChild(desc);
    }
    if (apiNote) {
      const stBox = document.createElement("div");
      stBox.className = "cm-doc-row";
      stBox.style.padding = "4px 6px";
      stBox.style.borderRadius = "3px";
      stBox.style.backgroundColor = "var(--surface)";
      stBox.style.borderLeft = apiStatus === "known_issue" ? "2px solid var(--fail)" : "2px solid var(--warn)";
      stBox.style.color = apiStatus === "known_issue" ? "var(--text)" : "var(--muted)";
      stBox.textContent = apiNote;
      card.appendChild(stBox);
    }

    if (item.entry?.params.length) {
      const sec = document.createElement("div");
      sec.className = "cm-doc-sec";
      const title = document.createElement("div");
      title.className = "cm-doc-sec-title";
      title.textContent = "Parameters";
      sec.appendChild(title);
      for (const p of item.entry.params) {
        const row = document.createElement("div");
        row.className = "cm-doc-row";
        const nm = appendColoredSpan(row, p.name, "var(--syn-prop)", true);
        nm.style.fontFamily = "var(--mono)";
        const tp = appendColoredSpan(row, ` (${p.type})`, "var(--syn-global)");
        tp.style.fontFamily = "var(--mono)";
        if (p.doc) appendColoredSpan(row, `: ${p.doc}`, "var(--muted)");
        sec.appendChild(row);
      }
      card.appendChild(sec);
    }

    if (item.entry?.returns.length) {
      const sec = document.createElement("div");
      sec.className = "cm-doc-sec";
      const title = document.createElement("div");
      title.className = "cm-doc-sec-title";
      title.textContent = "Returns";
      sec.appendChild(title);
      for (const r of item.entry.returns) {
        const row = document.createElement("div");
        row.className = "cm-doc-row";
        if (r.name) {
          const rn = appendColoredSpan(row, `${r.name}: `, "var(--syn-prop)", true);
          rn.style.fontFamily = "var(--mono)";
        }
        const tp = appendColoredSpan(row, r.type, "var(--syn-global)", true);
        tp.style.fontFamily = "var(--mono)";
        if (r.doc) appendColoredSpan(row, `: ${r.doc}`, "var(--muted)");
        sec.appendChild(row);
      }
      card.appendChild(sec);
    }
    if (item.entry) {
      const typeInfos = collectTypeInfos([
        ...item.entry.returns.map((r) => r.type),
        ...item.entry.params.map((p) => p.type),
      ]);
      if (typeInfos.length) {
        const fSec = document.createElement("div");
        fSec.className = "cm-doc-sec";
        const fTitle = document.createElement("div");
        fTitle.className = "cm-doc-sec-title";
        fTitle.textContent = "Fields & Types";
        fSec.appendChild(fTitle);
        for (const info of typeInfos.slice(0, 2)) {
          const hdr = document.createElement("div");
          hdr.className = "cm-doc-row";
          const hn = appendColoredSpan(hdr, info.name, "var(--syn-global)", true);
          hn.style.fontFamily = "var(--mono)";
          if (info.aliasDef) {
            appendColoredSpan(hdr, ` = ${info.aliasDef}`, "var(--muted)");
          } else if (info.doc) {
            appendColoredSpan(hdr, `: ${info.doc}`, "var(--muted)");
          }
          fSec.appendChild(hdr);
          for (const fld of info.fields.slice(0, 8)) {
            const fRow = document.createElement("div");
            fRow.className = "cm-doc-row";
            const fn = appendColoredSpan(fRow, `  .${fld.name}`, "var(--syn-prop)");
            fn.style.fontFamily = "var(--mono)";
            const ft = appendColoredSpan(fRow, `: ${fld.type}`, "var(--syn-global)");
            ft.style.fontFamily = "var(--mono)";
            if (fld.doc) appendColoredSpan(fRow, `: ${fld.doc}`, "var(--muted)");
            fSec.appendChild(fRow);
          }
          if (info.fields.length > 8) {
            const more = document.createElement("div");
            more.className = "cm-doc-row";
            appendColoredSpan(more, `  +${info.fields.length - 8} more fields…`, "var(--muted)");
            fSec.appendChild(more);
          }
        }
        card.appendChild(fSec);
      }
    }
    if (!item.entry && item.eventPayload) {
      const sec = document.createElement("div");
      sec.className = "cm-doc-sec";
      const title = document.createElement("div");
      title.className = "cm-doc-sec-title";
      title.textContent = `Event Payload (${item.eventPayload})`;
      sec.appendChild(title);
      const evFields = collectClassFields(item.eventPayload);
      if (evFields.length) {
        for (const fld of evFields.slice(0, 10)) {
          const row = document.createElement("div");
          row.className = "cm-doc-row";
          const fn = appendColoredSpan(row, `e.${fld.name}`, "var(--syn-prop)", true);
          fn.style.fontFamily = "var(--mono)";
          const ft = appendColoredSpan(row, `: ${fld.type}`, "var(--syn-global)");
          ft.style.fontFamily = "var(--mono)";
          if (fld.doc) appendColoredSpan(row, `: ${fld.doc}`, "var(--muted)");
          sec.appendChild(row);
        }
        if (evFields.length > 10) {
          const more = document.createElement("div");
          more.className = "cm-doc-row";
          appendColoredSpan(more, `+${evFields.length - 10} more fields…`, "var(--muted)");
          sec.appendChild(more);
        }
      } else {
        const row = document.createElement("div");
        row.className = "cm-doc-row";
        const pl = appendColoredSpan(row, item.eventPayload, "var(--syn-global)", true);
        pl.style.fontFamily = "var(--mono)";
        sec.appendChild(row);
      }
      card.appendChild(sec);
    }
    return card;
  }

  function buildCdalIdInfoDom(meta: NonNullable<RichCompletion["cdalMeta"]>): HTMLElement {
    const card = document.createElement("div");
    card.className = "cm-doc-card";
    const head = document.createElement("div");
    head.className = "cm-doc-head";
    const idPill = document.createElement("span");
    idPill.className = "cm-doc-pill";
    idPill.style.fontFamily = "var(--mono)";
    idPill.textContent = `CDAL ID #${meta.id}`;
    head.appendChild(idPill);
    const areaPill = document.createElement("span");
    areaPill.className = "cm-doc-pill";
    areaPill.textContent = meta.area || meta.kind;
    head.appendChild(areaPill);
    const stPill = document.createElement("span");
    stPill.className =
      meta.status === "verified" || meta.status === "resolved"
        ? "cm-doc-pill cm-doc-pill-safe"
        : "cm-doc-pill cm-doc-pill-changes";
    stPill.textContent = meta.status;
    head.appendChild(stPill);
    card.appendChild(head);

    const sig = document.createElement("div");
    sig.className = "cm-doc-sig";
    appendColoredSpan(sig, meta.name, "var(--syn-const)", true);
    card.appendChild(sig);

    if (meta.summary) {
      const desc = document.createElement("div");
      desc.className = "cm-doc-desc";
      desc.textContent = meta.summary;
      card.appendChild(desc);
    }
    return card;
  }

  async function bsxCompletionSource(ctx: CompletionContext): Promise<CompletionResult | null> {
    const pos = ctx.pos;
    const before = ctx.state.sliceDoc(0, pos);
    const full = ctx.state.doc.toString();

    const cdalCtx = detectCdalIdContext(before, rel);
    if (cdalCtx) {
      let options: RichCompletion[] = [];
      if (inTauri) {
        try {
          const hits = await api.search(cdalCtx.query, { include_retired: false }, 24);
          options = hits.rows.map((h) => {
            const cdalMeta = {
              id: h.id,
              name: h.name,
              kind: h.kind,
              status: h.status ?? "none",
              area: h.area,
              summary: h.summary ?? "",
            };
            return {
              label: h.name,
              detail: `#${h.id}`,
              info: () => buildCdalIdInfoDom(cdalMeta),
              type: "constant",
              apply: h.name,
              cdalMeta,
            };
          });
        } catch {
          options = [];
        }
      }
      if (!options.length && !ctx.explicit) return null;
      return {
        from: cdalCtx.prefixStart,
        options,
        validFor: /^[A-Za-z0-9_:]*$/,
      };
    }

    const found = getCompletions(before, ctx.explicit, full, rel);
    if (!found || !found.items.length) return null;

    const options: RichCompletion[] = found.items.map((item, idx) => ({
      label: item.label,
      detail: undefined,
      info: () => buildCompletionInfoDom(item),
      type:
        item.kind === "fn" ? "function" :
        item.kind === "prop" ? "property" :
        item.kind === "event" ? "enum" :
        item.kind === "var" ? "variable" : "keyword",
      boost: item.kind === "var" ? 20 : Math.max(0, 10 - Math.floor(idx / 5)),
      bsxMeta: item,
      apply: (viewInst, _completion, from, to) => {
        const txt = item.insert;
        viewInst.dispatch({
          changes: { from, to, insert: txt },
          selection: { anchor: from + txt.length },
        });
      },
    }));

    return {
      from: found.prefixStart,
      options,
      filter: false,
    };
  }

  const signatureTooltipField = StateField.define<readonly Tooltip[]>({
    create: () => [],
    update(_tooltips, tr) {
      const sel = tr.state.selection.main;
      if (!sel.empty || !rel.toLowerCase().endsWith(".lua")) return [];
      const before = tr.state.sliceDoc(Math.max(0, sel.head - 600), sel.head);
      const help = getSignatureHelp(before);
      if (!help) return [];
      return [
        {
          pos: sel.head,
          above: true,
          strictSide: false,
          create() {
            const dom = document.createElement("div");
            dom.className = "cm-sig-tip";
            dom.style.padding = "5px 8px";
            dom.style.maxWidth = "460px";

            const sig = document.createElement("div");
            sig.style.fontFamily = "var(--mono)";
            sig.style.fontSize = "11.5px";
            appendColoredSpan(sig, help.fn.name, "var(--syn-fn)", true);
            sig.appendChild(document.createTextNode("("));
            help.fn.params.forEach((p, idx) => {
              if (idx > 0) sig.appendChild(document.createTextNode(", "));
              const pSpan = document.createElement("span");
              if (idx === help.activeParam) {
                pSpan.style.color = "var(--accent)";
                pSpan.style.fontWeight = "700";
                pSpan.style.textDecoration = "underline";
              }
              appendColoredSpan(pSpan, p.name, idx === help.activeParam ? "var(--accent)" : "var(--text)", idx === help.activeParam);
              appendColoredSpan(pSpan, ": ", "var(--muted)");
              appendColoredSpan(pSpan, p.type, idx === help.activeParam ? "var(--accent)" : "var(--syn-global)");
              sig.appendChild(pSpan);
            });
            sig.appendChild(document.createTextNode(")"));
            if (help.fn.returns.length) {
              const retSpan = document.createElement("span");
              retSpan.style.color = "var(--syn-global)";
              retSpan.textContent = " -> " + help.fn.returns.map((r) => (r.name ? `${r.name}: ${r.type}` : r.type)).join(", ");
              sig.appendChild(retSpan);
            }
            dom.appendChild(sig);

            const activeDoc = help.fn.params[help.activeParam]?.doc || help.fn.doc;
            if (activeDoc) {
              const docEl = document.createElement("div");
              docEl.style.color = "var(--muted)";
              docEl.style.fontSize = "11px";
              docEl.style.marginTop = "2px";
              docEl.textContent = activeDoc;
              dom.appendChild(docEl);
            }
            return { dom };
          },
        },
      ];
    },
    provide: (f) => showTooltip.computeN([f], (state) => state.field(f)),
  });

  const bsxHover = hoverTooltip((viewInst, pos) => {
    const lineObj = viewInst.state.doc.lineAt(pos);
    const col = pos - lineObj.from;
    const text = lineObj.text;

    let evStart = col;
    let evEnd = col;
    while (evStart > 0 && /[A-Za-z0-9_]/.test(text[evStart - 1])) evStart--;
    while (evEnd < text.length && /[A-Za-z0-9_]/.test(text[evEnd])) evEnd++;
    if (evStart < evEnd && evStart > 0 && (text[evStart - 1] === '"' || text[evStart - 1] === "'")) {
      const evName = text.slice(evStart, evEnd);
      const evEntry = EVENT_BY_NAME.get(evName);
      if (evEntry && /\bbsx\.on\s*\(/.test(text.slice(0, evStart))) {
        return {
          pos: lineObj.from + evStart,
          end: lineObj.from + evEnd,
          above: true,
          create() {
            const dom = document.createElement("div");
            dom.style.padding = "9px 11px";
            dom.style.maxWidth = "440px";
            dom.appendChild(
              buildCompletionInfoDom({
                label: evEntry.name,
                insert: evEntry.name,
                detail: evEntry.payload,
                doc: evEntry.doc,
                kind: "event",
                returnType: evEntry.payload,
                eventPayload: evEntry.payload,
                category: "events",
                status: evEntry.status,
                statusNote: evEntry.statusNote,
              }),
            );
            return { dom };
          },
        };
      }
    }

    let start = col;
    let end = col;
    while (start > 0 && /[A-Za-z0-9_.:]/.test(text[start - 1])) start--;
    while (end < text.length && /[A-Za-z0-9_.]/.test(text[end])) end++;
    if (start >= end) return null;

    const sym = text.slice(start, end);
    const entry = lookupApiFunction(sym);
    if (!entry) return null;

    return {
      pos: lineObj.from + start,
      end: lineObj.from + end,
      above: true,
      create() {
        const dom = document.createElement("div");
        dom.style.padding = "9px 11px";
        dom.style.maxWidth = "440px";
        const arrow = entry.detail.indexOf(" -> ");
        const paramsText = arrow >= 0 ? entry.detail.slice(0, arrow).trim() : entry.detail;
        const returnType = arrow >= 0 ? entry.detail.slice(arrow + 4).trim() : "";
        dom.appendChild(
          buildCompletionInfoDom({
            label: entry.name,
            insert: entry.insert,
            detail: entry.detail,
            doc: entry.doc,
            kind: "fn",
            paramsText,
            returnType,
            entry,
            tier: entry.tier,
            category: entry.category,
            status: entry.status,
            statusNote: entry.statusNote,
          }),
        );
        return { dom };
      },
    };
  });

  function pushDiagnostics(viewInst: EditorView, diags: EditorDiagnostic[]) {
    const cmDiags: Diagnostic[] = [];
    const doc = viewInst.state.doc;
    for (const d of diags) {
      const ln = Math.max(1, Math.min(doc.lines, d.line || 1));
      const lineInfo = doc.line(ln);
      const from = Math.min(lineInfo.to, lineInfo.from + Math.max(0, (d.col ?? 1) - 1));
      const to = lineInfo.to > from ? lineInfo.to : lineInfo.from;
      cmDiags.push({
        from,
        to,
        severity: d.severity,
        message: d.message,
      });
    }
    viewInst.dispatch(setDiagnostics(viewInst.state, cmDiags));
  }

  function createState(text: string): EditorState {
    return EditorState.create({
      doc: text,
      extensions: [
        lineNumbers(),
        highlightActiveLineGutter(),
        highlightActiveLine(),
        history(),
        foldGutter(),
        drawSelection(),
        rectangularSelection(),
        indentOnInput(),
        indentUnit.of("  "),
        bracketMatching(),
        closeBrackets(),
        highlightSelectionMatches(),
        search({ top: true }),
        syntaxHighlighting(studioHighlight),
        themeCompartment.of(makeTheme(fontSize)),
        langCompartment.of(languageFor(rel)),
        lintGutter(),
        lintCompartment.of(linterFor(rel)),
        tooltips({
          position: "absolute",
          parent: tooltipPortal ?? undefined,
          tooltipSpace: () => {
            const r = tooltipPortal?.getBoundingClientRect();
            if (!r) {
              return { top: 0, left: 0, right: window.innerWidth, bottom: window.innerHeight };
            }
            return {
              top: r.top + 8,
              left: r.left + 8,
              right: r.right - 8,
              bottom: r.bottom - 8,
            };
          },
        }),
        autocompletion({
          override: [bsxCompletionSource],
          activateOnTyping: true,
          icons: true,
          maxRenderedOptions: 40,
          addToOptions: [
            {
              position: 45,
              render(completion: Completion) {
                const rich = completion as RichCompletion;
                const pText = rich.bsxMeta?.paramsText;
                if (!pText) return null;
                const el = document.createElement("span");
                el.className = "cm-completionDetail";
                el.style.fontFamily = "var(--mono)";
                el.textContent = pText;
                return el;
              },
            },
            {
              position: 80,
              render(completion: Completion) {
                const rich = completion as RichCompletion;
                const wrap = document.createElement("span");
                wrap.className = "cm-ac-meta";
                if (rich.cdalMeta) {
                  const pill = document.createElement("span");
                  pill.className = `cm-ac-tier ${rich.cdalMeta.status === "verified" || rich.cdalMeta.status === "resolved" ? "" : "cm-ac-tier-changes"}`;
                  pill.textContent = rich.cdalMeta.kind;
                  wrap.appendChild(pill);
                  const ret = document.createElement("span");
                  ret.className = "cm-ac-ret";
                  ret.textContent = rich.cdalMeta.status;
                  wrap.appendChild(ret);
                  return wrap;
                }
                const meta = rich.bsxMeta;
                if (!meta) return null;
                if (meta.tier === "changes" || meta.tier === "native") {
                  const tierEl = document.createElement("span");
                  tierEl.className = `cm-ac-tier cm-ac-tier-${meta.tier}`;
                  tierEl.textContent = meta.tier === "native" ? "Native" : "Changes";
                  wrap.appendChild(tierEl);
                }
                if (meta.returnType) {
                  const retEl = document.createElement("span");
                  retEl.className = "cm-ac-ret";
                  if (meta.kind === "event") {
                    retEl.style.color = "var(--syn-kw)";
                  } else if (meta.kind === "var") {
                    retEl.style.color = "var(--muted)";
                  }
                  retEl.textContent = meta.kind === "fn" ? `-> ${meta.returnType}` : meta.returnType;
                  wrap.appendChild(retEl);
                }
                return wrap.childNodes.length ? wrap : null;
              },
            },
          ],
        }),
        signatureTooltipField,
        bsxHover,
        keymap.of([
          {
            key: "Mod-s",
            run: () => {
              onSave?.();
              return true;
            },
          },
          { key: "Mod-/", run: toggleComment },
          { key: "Mod-g", run: gotoLine },
          { key: "Ctrl-Space", run: startCompletion },
          ...closeBracketsKeymap,
          ...completionKeymap,
          ...searchKeymap,
          ...foldKeymap,
          ...historyKeymap,
          indentWithTab,
          ...defaultKeymap,
        ]),
        EditorView.updateListener.of((u: ViewUpdate) => {
          if (u.docChanged && !ignoreExternalSync) {
            onchange?.(u.state.doc.toString());
          }
          if (u.selectionSet || u.docChanged) {
            const head = u.state.selection.main.head;
            const line = u.state.doc.lineAt(head);
            onCursorChange?.(line.number, head - line.from + 1);
          }
        }),
      ],
    });
  }

  export function insertAtCursor(snippet: string) {
    if (!view) return;
    const sel = view.state.selection.main;
    view.dispatch({
      changes: { from: sel.from, to: sel.to, insert: snippet },
      selection: { anchor: sel.from + snippet.length },
    });
    view.focus();
  }

  export function focus() {
    view?.focus();
  }

  export function textBeforeCursor(): string {
    if (!view) return "";
    const head = view.state.selection.main.head;
    return view.state.sliceDoc(0, head);
  }

  export function jumpToLine(ln: number) {
    if (!view) return;
    const clamped = Math.max(1, Math.min(view.state.doc.lines, ln));
    const lineInfo = view.state.doc.line(clamped);
    view.dispatch({
      selection: { anchor: lineInfo.from },
      effects: EditorView.scrollIntoView(lineInfo.from, { y: "center" }),
    });
    view.focus();
  }

  onMount(() => {
    if (!host) return;
    tooltipPortal = document.createElement("div");
    tooltipPortal.className = "cm-studio-tooltip-portal";
    Object.assign(tooltipPortal.style, {
      position: "fixed",
      inset: "0",
      pointerEvents: "none",
      zIndex: "60",
      overflow: "visible",
    });
    document.body.appendChild(tooltipPortal);
    currentDocKey = docKey;
    view = new EditorView({
      state: createState(value),
      parent: host,
    });
    pushDiagnostics(view, diagnostics);
    const head = view.state.selection.main.head;
    const line = view.state.doc.lineAt(head);
    onCursorChange?.(line.number, head - line.from + 1);
  });

  onDestroy(() => {
    view?.destroy();
    view = null;
    tooltipPortal?.remove();
    tooltipPortal = null;
  });

  $effect(() => {
    if (!view) return;
    if (docKey !== currentDocKey) {
      currentDocKey = docKey;
      view.setState(createState(value));
      pushDiagnostics(view, diagnostics);
      return;
    }
    const cur = view.state.doc.toString();
    if (value !== cur) {
      ignoreExternalSync = true;
      view.dispatch({
        changes: { from: 0, to: cur.length, insert: value },
      });
      ignoreExternalSync = false;
    }
  });

  $effect(() => {
    if (!view) return;
    view.dispatch({
      effects: [
        langCompartment.reconfigure(languageFor(rel)),
        lintCompartment.reconfigure(linterFor(rel)),
      ],
    });
  });

  $effect(() => {
    if (!view) return;
    view.dispatch({
      effects: themeCompartment.reconfigure(makeTheme(fontSize)),
    });
  });

  $effect(() => {
    void store.uiScale;
    view?.requestMeasure();
  });

  $effect(() => {
    if (!view) return;
    pushDiagnostics(view, diagnostics);
  });

  function handleWheel(e: WheelEvent) {
    if (!e.ctrlKey || !onFontZoom) return;
    e.preventDefault();
    onFontZoom(e.deltaY < 0 ? 1 : -1);
  }
</script>

<div class="cm-host" bind:this={host} onwheel={handleWheel}></div>

<style>
  .cm-host {
    position: relative;
    flex: 1;
    min-height: 0;
    overflow: hidden;
  }
  .cm-host :global(.cm-editor) {
    height: 100%;
    outline: none;
  }
  :global(.cm-studio-tooltip-portal > div) {
    background: transparent !important;
    width: 0 !important;
    height: 0 !important;
    pointer-events: none;
  }
</style>
