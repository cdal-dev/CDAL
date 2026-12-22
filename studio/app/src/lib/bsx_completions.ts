import { BSX_API_CATALOG, type BsxApiEntry, type BsxApiStatus } from "./bsx_api_catalog";

export interface BsxCompletion {
  label: string;
  insert: string;
  detail: string;
  doc: string;
  kind: "fn" | "prop" | "event" | "var" | "enum";
  paramsText?: string;
  returnType?: string;
  eventPayload?: string;
  entry?: BsxApiEntry;
  tier?: "safe" | "changes" | "native";
  category?: string;
  status?: BsxApiStatus;
  statusNote?: string;
}

function splitDetail(detail: string): { paramsText: string; returnType: string } {
  const trimmed = detail.trim();
  if (!trimmed) return { paramsText: "", returnType: "" };
  const arrow = trimmed.indexOf(" -> ");
  if (arrow >= 0) {
    return {
      paramsText: trimmed.slice(0, arrow).trim(),
      returnType: trimmed.slice(arrow + 4).trim(),
    };
  }
  if (trimmed.startsWith("(")) {
    return { paramsText: trimmed, returnType: "" };
  }
  return { paramsText: "", returnType: trimmed };
}

function stdFn(label: string, insert: string, detail: string, doc: string, category: string): BsxCompletion {
  const { paramsText, returnType } = splitDetail(detail);
  return { label, insert, detail, doc, kind: "fn", paramsText, returnType, category };
}

export interface SignatureHelpInfo {
  fn: BsxApiEntry;
  activeParam: number;
}

const LUA_STDLIB: BsxCompletion[] = [
  stdFn("math.floor", "math.floor(", "(x) -> integer", "Largest integer <= x.", "math"),
  stdFn("math.ceil", "math.ceil(", "(x) -> integer", "Smallest integer >= x.", "math"),
  stdFn("math.abs", "math.abs(", "(x) -> number", "Absolute value of x.", "math"),
  stdFn("math.min", "math.min(", "(x, ...) -> number", "Minimum argument.", "math"),
  stdFn("math.max", "math.max(", "(x, ...) -> number", "Maximum argument.", "math"),
  stdFn("math.sqrt", "math.sqrt(", "(x) -> number", "Square root of x.", "math"),
  stdFn("math.sin", "math.sin(", "(rad) -> number", "Sine (radians).", "math"),
  stdFn("math.cos", "math.cos(", "(rad) -> number", "Cosine (radians).", "math"),
  stdFn("math.rad", "math.rad(", "(deg) -> number", "Convert degrees to radians.", "math"),
  stdFn("math.deg", "math.deg(", "(rad) -> number", "Convert radians to degrees.", "math"),
  stdFn("string.format", 'string.format("%s", ', "(fmt, ...) -> string", "Format a bounded string (<= 64 KiB).", "string"),
  stdFn("string.find", "string.find(", "(s, pat, init?, plain?) -> integer?, integer?", "Find pattern or plain substring.", "string"),
  stdFn("string.sub", "string.sub(", "(s, i, j?) -> string", "Substring slice from index i to j.", "string"),
  stdFn("string.gsub", "string.gsub(", "(s, pat, repl, n?) -> string, integer", "Pattern substitution (bounded 64 KiB).", "string"),
  stdFn("string.lower", "string.lower(", "(s) -> string", "ASCII lowercase.", "string"),
  stdFn("string.upper", "string.upper(", "(s) -> string", "ASCII uppercase.", "string"),
  stdFn("table.insert", "table.insert(", "(list, [pos,] value)", "Insert value into array table.", "table"),
  stdFn("table.remove", "table.remove(", "(list, pos?) -> value", "Remove element from array table.", "table"),
  stdFn("table.concat", "table.concat(", "(list, sep?, i?, j?) -> string", "Join string elements (bounded).", "table"),
  stdFn("table.sort", "table.sort(", "(list, comp?)", "In-place array sort.", "table"),
  stdFn("pairs", "pairs(", "(t) -> iter", "Iterate key/value pairs.", "lua"),
  stdFn("ipairs", "ipairs(", "(t) -> iter", "Iterate 1..n integer indices.", "lua"),
  stdFn("tonumber", "tonumber(", "(v, base?) -> number?", "Parse number from string/value.", "lua"),
  stdFn("tostring", "tostring(", "(v) -> string", "Convert value to string.", "lua"),
  stdFn("pcall", "pcall(", "(fn, ...) -> boolean, ...", "Protected call returning ok, result-or-err.", "lua"),
  stdFn("xpcall", "xpcall(", "(fn, handler) -> boolean, ...", "Protected call with post-unwind error handler.", "lua"),
  stdFn("select", "select(", "(index, ...)", "Select vararg count or tail.", "lua"),
  stdFn("unpack", "unpack(", "(list, i?, j?)", "Return elements i..j as multiple results.", "lua"),
  stdFn("type", "type(", "(v) -> string", "Lua runtime type name.", "lua"),
  stdFn("assert", "assert(", "(v, msg?)", "Raise error if v is falsy.", "lua"),
];

const GENERATED_COMPLETIONS: BsxCompletion[] = [
  ...BSX_API_CATALOG.functions.map((f) => {
    const { paramsText, returnType } = splitDetail(f.detail);
    return {
      label: f.name,
      insert: f.insert,
      detail: f.detail,
      doc: f.doc,
      kind: "fn" as const,
      paramsText,
      returnType,
      entry: f,
      tier: f.tier,
      category: f.category,
      status: f.status,
      statusNote: f.statusNote,
    };
  }),
  ...BSX_API_CATALOG.properties.map((p) => ({
    label: p.name,
    insert: p.name,
    detail: p.type,
    doc: p.doc,
    kind: "prop" as const,
    paramsText: "",
    returnType: p.type,
    category: p.category,
  })),
  ...LUA_STDLIB,
];

// Deduplicate by label (first entry wins; e.g. rule:remove vs handle:off stay distinct, :set vs others).
const seenLabels = new Set<string>();
export const BSX_COMPLETIONS: BsxCompletion[] = GENERATED_COMPLETIONS.filter((c) => {
  if (seenLabels.has(c.label)) return false;
  seenLabels.add(c.label);
  return true;
});

const FN_BY_NAME = new Map<string, BsxApiEntry>();
const FN_BY_METHOD = new Map<string, BsxApiEntry>();
for (const f of BSX_API_CATALOG.functions) {
  if (!FN_BY_NAME.has(f.name)) {
    FN_BY_NAME.set(f.name, f);
  }
  const colonIdx = f.name.indexOf(":");
  if (colonIdx >= 0) {
    const suffix = f.name.slice(colonIdx);
    if (!FN_BY_METHOD.has(suffix)) {
      FN_BY_METHOD.set(suffix, f);
    }
  }
}

export function lookupApiFunction(sym: string): BsxApiEntry | undefined {
  const exact = FN_BY_NAME.get(sym);
  if (exact) return exact;
  const colonIdx = sym.indexOf(":");
  if (colonIdx >= 0) {
    const suffix = sym.slice(colonIdx);
    return FN_BY_NAME.get(suffix) ?? FN_BY_METHOD.get(suffix);
  }
  return undefined;
}

export function collectLuaLocals(source: string): string[] {
  const names = new Set<string>();
  const re = /\b(?:local\s+(?:function\s+)?([A-Za-z_][A-Za-z0-9_]*)|function\s+([A-Za-z_][A-Za-z0-9_]*))\b/g;
  let m: RegExpExecArray | null;
  while ((m = re.exec(source)) !== null) {
    const id = m[1] || m[2];
    if (id && id.length >= 2) names.add(id);
  }
  return Array.from(names).sort();
}

export function getCompletions(
  textBeforeCursor: string,
  manual: boolean,
  fullText = "",
  rel = "main.lua",
): { prefixStart: number; items: BsxCompletion[] } | null {
  const lineStart = textBeforeCursor.lastIndexOf("\n") + 1;
  const line = textBeforeCursor.slice(lineStart);
  const lowerRel = rel.toLowerCase();

  // 0) String literal contexts in Lua
  const eventMatch = line.match(/\bbsx\.on\s*\(\s*["']([A-Za-z0-9_]*)$/);
  if (eventMatch) {
    const q = eventMatch[1].toLowerCase();
    const items: BsxCompletion[] = BSX_API_CATALOG.events
      .filter((ev) => !q || ev.name.toLowerCase().includes(q))
      .map((ev) => ({
        label: ev.name,
        insert: ev.name,
        detail: ev.payload,
        doc: ev.doc,
        kind: "event",
        returnType: ev.payload,
        eventPayload: ev.payload,
        category: "events",
        status: ev.status,
        statusNote: ev.statusNote,
      }));
    return items.length ? { prefixStart: textBeforeCursor.length - eventMatch[1].length, items } : null;
  }

  const panelMatch = line.match(/\bgame\.ui\.(?:open_panel|close_panel)\s*\(\s*["']([A-Za-z0-9_]*)$/);
  if (panelMatch) {
    const q = panelMatch[1].toLowerCase();
    const items: BsxCompletion[] = BSX_API_CATALOG.panels
      .filter((p) => !q || p.toLowerCase().includes(q))
      .map((p) => ({
        label: p,
        insert: p,
        detail: "known-safe UI panel",
        doc: `Open native panel '${p}' via game.ui.open_panel.`,
        kind: "enum",
        returnType: "panel",
        category: "game.ui",
      }));
    return items.length ? { prefixStart: textBeforeCursor.length - panelMatch[1].length, items } : null;
  }

  // JSON script.json "uses" capability completion
  if (lowerRel.endsWith("script.json")) {
    const tail = textBeforeCursor.slice(Math.max(0, textBeforeCursor.length - 512));
    if (/"uses"\s*:\s*\[[^\]]*$/.test(tail)) {
      const m = line.match(/"([A-Za-z0-9_]*)$/);
      if (m) {
        const q = m[1].toLowerCase();
        const items: BsxCompletion[] = BSX_API_CATALOG.capabilities
          .filter((c) => !q || c.name.toLowerCase().includes(q))
          .map((c) => ({
            label: c.name,
            insert: c.name,
            detail: "capability",
            doc: c.doc,
            kind: "enum",
            returnType: "uses",
            category: "script.json",
          }));
        return items.length ? { prefixStart: textBeforeCursor.length - m[1].length, items } : null;
      }
    }
    return null;
  }

  // 1) Method syntax obj:method
  const methodMatch = line.match(/:([A-Za-z_0-9]*)$/);
  if (methodMatch) {
    const query = methodMatch[1].toLowerCase();
    const methodItems = BSX_COMPLETIONS.filter((c) => {
      const colonIdx = c.label.indexOf(":");
      if (colonIdx === -1) return false;
      const methodName = c.label.slice(colonIdx + 1).toLowerCase();
      return !query || methodName.startsWith(query);
    });
    if (!methodItems.length) return null;
    // Normalize label to ":method" when replacing ":prefix"
    const normalized = methodItems.map((m) => {
      const colonIdx = m.label.indexOf(":");
      if (colonIdx <= 0) return m;
      return {
        ...m,
        label: m.label.slice(colonIdx),
        insert: m.insert.slice(m.insert.indexOf(":")),
      };
    });
    return { prefixStart: textBeforeCursor.length - methodMatch[0].length, items: normalized };
  }

  // 2) Dotted chain bsx. / game. / cdal. / mem. / math.
  const dotMatch = line.match(/([A-Za-z_][A-Za-z0-9_]*(?:\.[A-Za-z0-9_]*)+)$/);
  if (dotMatch) {
    const q = dotMatch[1].toLowerCase();
    const items = BSX_COMPLETIONS.filter((c) => !c.label.includes(":") && c.label.toLowerCase().startsWith(q));
    if (!items.length) return null;
    return { prefixStart: textBeforeCursor.length - dotMatch[1].length, items };
  }

  // 3) Bare identifier completion (manual Ctrl+Space or >= 2 characters)
  const wordMatch = line.match(/([A-Za-z_][A-Za-z0-9_]*)$/);
  const q = wordMatch ? wordMatch[1].toLowerCase() : "";
  if (manual || q.length >= 2) {
    const prefixStart = wordMatch ? textBeforeCursor.length - wordMatch[1].length : textBeforeCursor.length;
    const apiMatches = BSX_COMPLETIONS.filter(
      (c) => !c.label.includes(":") && (!q || c.label.toLowerCase().startsWith(q) || (q.length >= 3 && c.label.toLowerCase().includes(q))),
    );
    const localItems: BsxCompletion[] = (fullText ? collectLuaLocals(fullText) : [])
      .filter((id) => id !== wordMatch?.[1] && (!q || id.toLowerCase().startsWith(q)))
      .slice(0, 12)
      .map((id) => ({
        label: id,
        insert: id,
        detail: "local",
        doc: "Declared in this file",
        kind: "var",
        paramsText: "",
        returnType: "local",
      }));
    const combined = [...localItems, ...apiMatches].slice(0, 40);
    return combined.length ? { prefixStart, items: combined } : null;
  }
  return null;
}

export function getSignatureHelp(textBeforeCursor: string): SignatureHelpInfo | null {
  const windowText = textBeforeCursor.slice(Math.max(0, textBeforeCursor.length - 600));
  // Walk backwards specifically from cursor to match the active innermost '(' and count top-level commas inside it.
  let depth = 0;
  let commaCount = 0;
  let openParenIdx = -1;
  let quote: string | null = null;
  for (let i = windowText.length - 1; i >= 0; i--) {
    const ch = windowText[i];
    if (ch === '"' || ch === "'") {
      quote = quote === ch ? null : quote ?? ch;
      continue;
    }
    if (quote) continue;
    if (ch === ")") {
      depth++;
    } else if (ch === "(") {
      if (depth === 0) {
        openParenIdx = i;
        break;
      }
      depth--;
    } else if (ch === "," && depth === 0) {
      commaCount++;
    }
  }

  if (openParenIdx <= 0) return null;
  const beforeParen = windowText.slice(0, openParenIdx).trimEnd();
  const methodCall = beforeParen.match(/:([A-Za-z_][A-Za-z0-9_]*)$/);
  if (methodCall) {
    const fn = lookupApiFunction(`:${methodCall[1]}`);
    return fn ? { fn, activeParam: commaCount } : null;
  }
  const fnCall = beforeParen.match(/([A-Za-z_][A-Za-z0-9_]*(?:\.[A-Za-z0-9_]+)*)$/);
  if (fnCall) {
    const fn = lookupApiFunction(fnCall[1]);
    return fn ? { fn, activeParam: commaCount } : null;
  }
  return null;
}

export function detectCdalIdContext(
  textBeforeCursor: string,
  rel: string,
): { prefixStart: number; query: string } | null {
  const lineStart = textBeforeCursor.lastIndexOf("\n") + 1;
  const line = textBeforeCursor.slice(lineStart);
  const luaCall = line.match(/\bcdal\.(?:address|value|rule|patch|status)\s*\(\s*["']([A-Za-z0-9_:]*)$/);
  if (luaCall) {
    return {
      prefixStart: textBeforeCursor.length - luaCall[1].length,
      query: luaCall[1],
    };
  }
  if (rel.toLowerCase().endsWith("script.json")) {
    const tail = textBeforeCursor.slice(Math.max(0, textBeforeCursor.length - 512));
    if (/"needs_ids"\s*:\s*\[[^\]]*$/.test(tail)) {
      const m = line.match(/"([A-Za-z0-9_:]*)$/);
      if (m) {
        return {
          prefixStart: textBeforeCursor.length - m[1].length,
          query: m[1],
        };
      }
    }
  }
  return null;
}
