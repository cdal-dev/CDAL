//! Model Context Protocol (MCP) server over stdio JSON-RPC 2.0 (`cdal-studio mcp`).
//!
//! Exposes CDAL ID search, BSX Lua API docs, script verification, offline mock-world tests,
//! deploy INI preflight, live game log tails, and opt-in `--allow-deploy` deployment.

#[path = "mcp_ui.rs"]
mod ui;
pub use ui::{create_designer_binding, save_designer_document};
use std::io::{BufRead, Write};
use std::path::{Path, PathBuf};

use serde::Serialize;
use serde_json::{json, Value};

use crate::catalog::{Catalog, Filter};
use crate::{check, doctor, hookslog, scripter, Result, STUDIO_VERSION};

#[derive(Debug, Clone, Default)]
pub struct McpConfig {
    pub game: Option<PathBuf>,
    pub sdk: Option<PathBuf>,
    pub allow_deploy: bool,
    pub ui_root: Option<PathBuf>,
    pub designer: ui::Designer,
}

#[derive(Debug, Clone, Serialize)]
struct LuaApiItem {
    name: String,
    params: String,
    doc: String,
}

fn find_bin64(arg_game: Option<&str>, cfg: &McpConfig) -> std::result::Result<PathBuf, String> {
    if let Some(g) = arg_game.filter(|s| !s.trim().is_empty()) {
        return Ok(doctor::normalize_game_path(Path::new(g)));
    }
    if let Some(ref g) = cfg.game {
        return Ok(doctor::normalize_game_path(g));
    }
    doctor::find_games()
        .into_iter()
        .next()
        .ok_or_else(|| "no Crimson Desert bin64 folder found; pass --game or `game` argument".to_string())
}

fn parse_lua_api_summary(path: &Path, query: Option<&str>, limit: usize) -> Vec<LuaApiItem> {
    let Ok(raw) = std::fs::read_to_string(path) else {
        return Vec::new();
    };
    let q = query.unwrap_or("").trim().to_ascii_lowercase();
    let mut doc_lines: Vec<String> = Vec::new();
    let mut out = Vec::new();

    for raw_line in raw.lines() {
        let line = raw_line.trim();
        if let Some(rest) = line.strip_prefix("---") {
            let clean = rest.strip_prefix('@').unwrap_or(rest).trim();
            if !clean.is_empty() {
                doc_lines.push(clean.to_string());
            }
            continue;
        }
        if let Some(rest) = line.strip_prefix("function ") {
            if let Some(paren) = rest.find('(') {
                let close = rest[paren + 1..].find(')').map(|c| paren + 1 + c).unwrap_or(rest.len());
                let name = rest[..paren].trim().to_string();
                let params = rest[paren + 1..close.min(rest.len())].trim().to_string();
                let doc = doc_lines.join(" | ");
                let hay = format!("{name} {params} {doc}").to_ascii_lowercase();
                if q.is_empty() || hay.contains(&q) {
                    out.push(LuaApiItem { name, params, doc });
                    if out.len() >= limit {
                        break;
                    }
                }
            }
            doc_lines.clear();
            continue;
        }
        if !line.starts_with("local ") && !line.is_empty() {
            doc_lines.clear();
        }
    }
    out
}

fn tail_lines(path: &Path, max: usize) -> std::result::Result<Vec<String>, String> {
    use std::io::{Read, Seek, SeekFrom};
    if !path.is_file() {
        return Err(format!("log file not found: {}", path.display()));
    }
    let mut f = std::fs::File::open(path).map_err(|e| format!("{}: {e}", path.display()))?;
    let len = f.metadata().map_err(|e| e.to_string())?.len();
    let start = len.saturating_sub(256 << 10);
    f.seek(SeekFrom::Start(start)).map_err(|e| e.to_string())?;
    let mut buf = Vec::new();
    f.read_to_end(&mut buf).map_err(|e| e.to_string())?;
    let text = String::from_utf8_lossy(&buf);
    let mut lines: Vec<&str> = text.lines().collect();
    if start > 0 && !lines.is_empty() {
        lines.remove(0);
    }
    Ok(lines[lines.len().saturating_sub(max)..]
        .iter()
        .map(|s| s.to_string())
        .collect())
}

fn tools_schema(allow_deploy: bool) -> Value {
    let mut list = vec![
        json!({
            "name": "search_cdal_ids",
            "description": "Search Crimson Desert CDAL IDs by name, description words, or numeric ID.",
            "inputSchema": {
                "type": "object",
                "properties": {
                    "query": { "type": "string" },
                    "kind": { "type": "string", "enum": ["function", "code", "data", "vtable", "offset"] },
                    "area": { "type": "string" },
                    "has_value_on": { "type": "string" },
                    "limit": { "type": "integer", "minimum": 1, "maximum": 100 }
                },
                "required": ["query"]
            }
        }),
        json!({
            "name": "get_cdal_id",
            "description": "Inspect one CDAL ID by number or exact name (short C++, cdal::ids::..., CDAL_ID_...), including per-build values and signatures.",
            "inputSchema": {
                "type": "object",
                "properties": {
                    "id_or_name": { "type": ["string", "integer"] }
                },
                "required": ["id_or_name"]
            }
        }),
        json!({
            "name": "list_bsx_lua_api",
            "description": "List or filter documented BSX Lua functions, parameters, and return types from bsx/lua/types/bsx.lua.",
            "inputSchema": {
                "type": "object",
                "properties": {
                    "query": { "type": "string" },
                    "limit": { "type": "integer", "minimum": 1, "maximum": 250 }
                }
            }
        }),
        json!({
            "name": "check_script",
            "description": "Check a BSX script folder's manifest, Lua syntax, declared CDAL IDs, tier gates and 256 KiB limit per Lua source file (main.lua and each local require module).",
            "inputSchema": {
                "type": "object",
                "properties": { "path": { "type": "string" } },
                "required": ["path"]
            }
        }),
        json!({
            "name": "test_script_offline",
            "description": "Run bsx-lua-run --mock-world offline against a BSX Lua script folder without launching the game.",
            "inputSchema": {
                "type": "object",
                "properties": { "path": { "type": "string" } },
                "required": ["path"]
            }
        }),
        json!({
            "name": "preflight_ini",
            "description": "Inspect which BSX / BSX.Lua / BSX.Overlay INI settings a script needs compared against the game folder.",
            "inputSchema": {
                "type": "object",
                "properties": {
                    "path": { "type": "string" },
                    "game": { "type": "string" }
                },
                "required": ["path"]
            }
        }),
        json!({
            "name": "read_live_log",
            "description": "Read the recent lines of BSX/bsx.log or CDAL/hooks.log from the game's bin64 folder.",
            "inputSchema": {
                "type": "object",
                "properties": {
                    "game": { "type": "string" },
                    "source": { "type": "string", "enum": ["bsx", "hooks"] },
                    "lines": { "type": "integer", "minimum": 1, "maximum": 500 }
                }
            }
        }),
        json!({
            "name": "inspect_game",
            "description": "Read-only snapshot of the running game via BSX.Lua.DevBridge.v1 (player state, camera pose, nearby actors, hook conflicts, script statuses). Requires [Lua] DevMode=1.",
            "inputSchema": {
                "type": "object",
                "properties": {}
            }
        }),
        json!({
            "name": "search_items",
            "description": "Read-only search of loaded ItemInfo definitions in the running game via BSX.Lua.DevBridge.v1 (row, key, internal_name, display_name, max_stack, max_durability, dyeable, cooldown_ms).",
            "inputSchema": {
                "type": "object",
                "properties": {
                    "query": { "type": "string" },
                    "limit": { "type": "integer", "minimum": 1, "maximum": 100 }
                },
                "required": ["query"]
            }
        }),
        json!({
            "name": "search_table",
            "description": "Read-only search across loaded game definition tables in the running game (items, characters, skills, buffs, quests, stores, craft_tools, recipes) with cursor pagination.",
            "inputSchema": {
                "type": "object",
                "properties": {
                    "table": { "type": "string", "enum": ["items", "characters", "skills", "buffs", "quests", "stores", "craft_tools", "recipes"] },
                    "query": { "type": "string" },
                    "limit": { "type": "integer", "minimum": 1, "maximum": 100 },
                    "cursor": { "type": "integer", "minimum": 0, "maximum": 65535 }
                },
                "required": ["table"]
            }
        }),
        json!({
            "name": "watch_events",
            "description": "Poll recent live BSX events from the DevMode=1 ring buffer via BSX.Lua.DevBridge.v1 (up to 200 entries; supports incremental since_seq and substring filter).",
            "inputSchema": {
                "type": "object",
                "properties": {
                    "since_seq": { "type": "integer", "minimum": 0 },
                    "limit": { "type": "integer", "minimum": 1, "maximum": 200 },
                    "filter": { "type": "string" }
                }
            }
        }),
    ];

    list.extend(ui::tools());
    list.push(json!({
        "name": "deploy_and_approve",
        "description": if allow_deploy {
            "Copy a BSX Lua script into bin64/BSX/scripts and write its Changes/Native SHA-256 approval to BSX.Lua.dll.ini."
        } else {
            "Deploy & approve a BSX Lua script (currently disabled; start `cdal-studio mcp --allow-deploy` to enable)."
        },
        "inputSchema": {
            "type": "object",
            "properties": {
                "path": { "type": "string" },
                "game": { "type": "string" },
                "script_id": { "type": "string" }
            },
            "required": ["path"]
        }
    }));

    json!({ "tools": list })
}

fn call_tool(cat: &Catalog, cfg: &McpConfig, name: &str, args: &Value) -> std::result::Result<Value, String> {
    if name.starts_with("ui_") {
        return cfg.designer.call(cfg, name, args);
    }
    match name {
        "search_cdal_ids" => {
            let query = args.get("query").and_then(|v| v.as_str()).unwrap_or("");
            let limit = args.get("limit").and_then(|v| v.as_u64()).unwrap_or(25).clamp(1, 100) as usize;
            let filter = Filter {
                kind: args.get("kind").and_then(|v| v.as_str()).map(String::from),
                area: args.get("area").and_then(|v| v.as_str()).map(String::from),
                has_value_on: args.get("has_value_on").and_then(|v| v.as_str()).map(String::from),
                include_retired: false,
            };
            let latest = cat.latest().map(|b| b.build.clone());
            let hits = cat.search(query, &filter, limit);
            let rows: Vec<Value> = hits
                .iter()
                .map(|h| {
                    let id = &cat.ids[h.index];
                    let latest_status = latest.as_deref().and_then(|b| id.value_on(b)).map(|v| &v.status);
                    json!({
                        "id": id.id,
                        "name": id.short_cpp(),
                        "kind": id.kind,
                        "area": id.area,
                        "latest_status": latest_status,
                        "description": id.description,
                    })
                })
                .collect();
            Ok(json!({ "latest_build": latest, "count": rows.len(), "ids": rows }))
        }
        "get_cdal_id" => {
            let raw = args.get("id_or_name").ok_or("missing `id_or_name`")?;
            let found = if let Some(n) = raw.as_u64() {
                cat.get(n as u32)
            } else if let Some(s) = raw.as_str() {
                s.trim().parse::<u32>().ok().and_then(|n| cat.get(n)).or_else(|| cat.by_name(s))
            } else {
                None
            };
            let id = found.ok_or_else(|| format!("CDAL ID not found: {raw}"))?;
            serde_json::to_value(id).map_err(|e| e.to_string())
        }
        "list_bsx_lua_api" => {
            let types_path = scripter::find_types_lua(cfg.sdk.as_deref())
                .ok_or("bsx/lua/types/bsx.lua not found; pass --sdk")?;
            let query = args.get("query").and_then(|v| v.as_str());
            let limit = args.get("limit").and_then(|v| v.as_u64()).unwrap_or(100).clamp(1, 250) as usize;
            let items = parse_lua_api_summary(&types_path, query, limit);
            Ok(json!({ "source": types_path.display().to_string(), "count": items.len(), "functions": items }))
        }
        "check_script" => {
            let path = args.get("path").and_then(|v| v.as_str()).ok_or("missing `path`")?;
            let rep = check::run(cat, Path::new(path)).map_err(|e| e.to_string())?;
            serde_json::to_value(rep).map_err(|e| e.to_string())
        }
        "test_script_offline" => {
            let path = args.get("path").and_then(|v| v.as_str()).ok_or("missing `path`")?;
            let res = scripter::run_offline_test(Path::new(path), cfg.sdk.as_deref()).map_err(|e| e.to_string())?;
            serde_json::to_value(res).map_err(|e| e.to_string())
        }
        "preflight_ini" => {
            let path = args.get("path").and_then(|v| v.as_str()).ok_or("missing `path`")?;
            let bin = find_bin64(args.get("game").and_then(|v| v.as_str()), cfg)?;
            let rep = scripter::deploy_preflight(Path::new(path), &bin).map_err(|e| e.to_string())?;
            serde_json::to_value(rep).map_err(|e| e.to_string())
        }
        "read_live_log" => {
            let bin = find_bin64(args.get("game").and_then(|v| v.as_str()), cfg)?;
            let src = args.get("source").and_then(|v| v.as_str()).unwrap_or("bsx");
            let max = args.get("lines").and_then(|v| v.as_u64()).unwrap_or(120).clamp(1, 500) as usize;
            if src == "hooks" {
                let p = bin.join("CDAL").join("hooks.log");
                if !p.is_file() {
                    return Err(format!("log file not found: {}", p.display()));
                }
                let chunk = hookslog::read_from(&p, 0, 0).map_err(|e| e.to_string())?;
                let start = chunk.entries.len().saturating_sub(max);
                Ok(json!({ "path": p.display().to_string(), "entries": &chunk.entries[start..] }))
            } else {
                let p = bin.join("BSX").join("bsx.log");
                let lines = tail_lines(&p, max)?;
                Ok(json!({ "path": p.display().to_string(), "lines": lines }))
            }
        }
        "deploy_and_approve" => {
            if !cfg.allow_deploy {
                return Err("deploy_and_approve is disabled unless `cdal-studio mcp --allow-deploy` was passed".into());
            }
            let path = args.get("path").and_then(|v| v.as_str()).ok_or("missing `path`")?;
            let bin = find_bin64(args.get("game").and_then(|v| v.as_str()), cfg)?;
            let script_id = args.get("script_id").and_then(|v| v.as_str());
            let out = scripter::deploy_and_approve(Path::new(path), &bin, script_id).map_err(|e| e.to_string())?;
            serde_json::to_value(out).map_err(|e| e.to_string())
        }
        "inspect_game" => {
            let r = crate::dev_bridge::inspect();
            if !r.connected || !r.ok {
                return Err(r.error.unwrap_or_else(|| "BSX Lua DevBridge offline".to_string()));
            }
            serde_json::to_value(r).map_err(|e| e.to_string())
        }
        "search_items" => {
            let query = args.get("query").and_then(|v| v.as_str()).unwrap_or("");
            let limit = args.get("limit").and_then(|v| v.as_u64()).map(|n| n.clamp(1, 100) as u32);
            let r = crate::dev_bridge::item_search(query, limit);
            if !r.connected || !r.ok {
                return Err(r.error.unwrap_or_else(|| "item search failed".to_string()));
            }
            serde_json::to_value(r).map_err(|e| e.to_string())
        }
        "search_table" => {
            let table = args.get("table").and_then(|v| v.as_str()).unwrap_or("items");
            let query = args.get("query").and_then(|v| v.as_str()).unwrap_or("");
            let limit = args.get("limit").and_then(|v| v.as_u64()).map(|n| n.clamp(1, 100) as u32);
            let cursor = args.get("cursor").and_then(|v| v.as_u64()).map(|n| n.clamp(0, 65535) as u32);
            let r = crate::dev_bridge::table_search(table, query, limit, cursor);
            if !r.connected || !r.ok {
                return Err(r.error.unwrap_or_else(|| "table search failed".to_string()));
            }
            serde_json::to_value(r).map_err(|e| e.to_string())
        }
        "watch_events" => {
            let since_seq = args.get("since_seq").and_then(|v| v.as_u64());
            let limit = args.get("limit").and_then(|v| v.as_u64()).map(|n| n.clamp(1, 200) as u32);
            let filter = args.get("filter").and_then(|v| v.as_str());
            let r = crate::dev_bridge::event_spy(since_seq, limit, filter);
            if !r.connected || !r.ok {
                return Err(r.error.unwrap_or_else(|| "BSX Lua DevBridge offline".to_string()));
            }
            serde_json::to_value(r).map_err(|e| e.to_string())
        }
        other => Err(format!("unknown MCP tool: {other}")),
    }
}

pub fn handle_request(cat: &Catalog, cfg: &McpConfig, msg: &Value) -> Option<Value> {
    let id = msg.get("id").cloned();
    let method = msg.get("method").and_then(|m| m.as_str()).unwrap_or("");
    let params = msg.get("params").unwrap_or(&Value::Null);

    // Notifications without an `id` produce no JSON-RPC response.
    let id = id?;

    let ok = |result: Value| {
        json!({
            "jsonrpc": "2.0",
            "id": id,
            "result": result,
        })
    };
    let err = |code: i64, message: &str| {
        json!({
            "jsonrpc": "2.0",
            "id": id,
            "error": { "code": code, "message": message },
        })
    };

    let resp = match method {
        "initialize" => ok(json!({
            "protocolVersion": match params.get("protocolVersion").and_then(Value::as_str) {
                Some(v @ ("2025-11-25" | "2025-06-18" | "2025-03-26")) => v,
                _ => "2024-11-05",
            },
            "capabilities": {
                "tools": {},
                "resources": {},
            },
            "serverInfo": {
                "name": "cdal-studio",
                "version": STUDIO_VERSION,
            }
        })),
        "ping" => ok(json!({})),
        "tools/list" => ok(tools_schema(cfg.allow_deploy)),
        "tools/call" => {
            let Some(name) = params.get("name").and_then(|n| n.as_str()) else {
                return Some(err(-32602, "missing params.name"));
            };
            let args = params.get("arguments").unwrap_or(&Value::Null);
            match call_tool(cat, cfg, name, args) {
                Ok(mut payload) if name.starts_with("ui_") => {
                    let image = payload.as_object_mut().and_then(|o| o.remove("_png"));
                    let mut content = vec![json!({"type":"text","text":payload.to_string()})];
                    if let Some(Value::String(data)) = image {
                        content.push(json!({"type":"image","mimeType":"image/png","data":data}));
                    }
                    ok(json!({"content":content,"structuredContent":payload,"isError":false}))
                }
                Ok(payload) => ok(json!({
                    "content": [{
                        "type": "text",
                        "text": serde_json::to_string_pretty(&payload).unwrap_or_default(),
                    }],
                    "isError": false,
                })),
                Err(msg) => ok(json!({
                    "content": [{ "type": "text", "text": msg }],
                    "isError": true,
                })),
            }
        }
        "resources/list" => ok(json!({
            "resources": [{
                "uri": "cdal://bsx-lua-types",
                "name": "BSX Lua Type Definitions",
                "description": "EmmyLua declarations for bsx, game, cdal, config, and mem APIs.",
                "mimeType": "text/x-lua",
            }]
        })),
        "resources/read" => {
            let uri = params.get("uri").and_then(|u| u.as_str()).unwrap_or("");
            if uri != "cdal://bsx-lua-types" {
                err(-32602, &format!("unknown resource URI: {uri}"))
            } else {
                match scripter::find_types_lua(cfg.sdk.as_deref()).and_then(|p| std::fs::read_to_string(p).ok()) {
                    Some(text) => ok(json!({
                        "contents": [{
                            "uri": uri,
                            "mimeType": "text/x-lua",
                            "text": text,
                        }]
                    })),
                    None => err(-32002, "bsx/lua/types/bsx.lua not found"),
                }
            }
        }
        other => err(-32601, &format!("method not found: {other}")),
    };
    Some(resp)
}

pub fn handle_line(cat: &Catalog, cfg: &McpConfig, line: &str) -> Option<String> {
    let trimmed = line.trim();
    if trimmed.is_empty() {
        return None;
    }
    let msg: Value = match serde_json::from_str(trimmed) {
        Ok(v) => v,
        Err(e) => {
            return Some(
                json!({
                    "jsonrpc": "2.0",
                    "id": Value::Null,
                    "error": { "code": -32700, "message": format!("parse error: {e}") },
                })
                .to_string(),
            );
        }
    };
    handle_request(cat, cfg, &msg).map(|v| v.to_string())
}

pub fn serve_stdio(cat: &Catalog, cfg: &McpConfig) -> Result<()> {
    let stdin = std::io::stdin();
    let stdout = std::io::stdout();
    let mut out = stdout.lock();
    for line in stdin.lock().lines() {
        let line = line?;
        if let Some(reply) = handle_line(cat, cfg, &line) {
            writeln!(out, "{reply}")?;
            out.flush()?;
        }
    }
    Ok(())
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn mcp_initialize_tools_search_and_resource() {
        let cat = Catalog::embedded().unwrap();
        let cfg = McpConfig::default();

        // Notification yields no response
        assert!(handle_line(&cat, &cfg, r#"{"jsonrpc":"2.0","method":"notifications/initialized"}"#).is_none());

        // Initialize
        let init: Value = serde_json::from_str(
            &handle_line(&cat, &cfg, r#"{"jsonrpc":"2.0","id":1,"method":"initialize","params":{}}"#).unwrap(),
        )
        .unwrap();
        assert_eq!(init["result"]["serverInfo"]["name"], "cdal-studio");

        // Tools list & search_cdal_ids call
        let list: Value = serde_json::from_str(
            &handle_line(&cat, &cfg, r#"{"jsonrpc":"2.0","id":2,"method":"tools/list"}"#).unwrap(),
        )
        .unwrap();
        let tools = list["result"]["tools"].as_array().unwrap();
        assert!(tools.len() >= 10);
        assert!(tools.iter().any(|t| t["name"] == "watch_events"));
        assert!(tools.iter().any(|t| t["name"] == "search_table"));
        let check = tools.iter().find(|t| t["name"] == "check_script").unwrap();
        assert!(check["description"].as_str().unwrap().contains("256 KiB limit per Lua source file"));

        let search: Value = serde_json::from_str(
            &handle_line(
                &cat,
                &cfg,
                r#"{"jsonrpc":"2.0","id":3,"method":"tools/call","params":{"name":"search_cdal_ids","arguments":{"query":"ApplyStatDelta","limit":5}}}"#,
            )
            .unwrap(),
        )
        .unwrap();
        assert_eq!(search["result"]["isError"], false);
        assert!(search["result"]["content"][0]["text"]
            .as_str()
            .unwrap()
            .contains("ApplyStatDelta"));

        // deploy_and_approve refused without --allow-deploy
        let denied: Value = serde_json::from_str(
            &handle_line(
                &cat,
                &cfg,
                r#"{"jsonrpc":"2.0","id":4,"method":"tools/call","params":{"name":"deploy_and_approve","arguments":{"path":"."}}}"#,
            )
            .unwrap(),
        )
        .unwrap();
        assert_eq!(denied["result"]["isError"], true);

        // resources/read bsx-lua-types
        let res: Value = serde_json::from_str(
            &handle_line(
                &cat,
                &cfg,
                r#"{"jsonrpc":"2.0","id":5,"method":"resources/read","params":{"uri":"cdal://bsx-lua-types"}}"#,
            )
            .unwrap(),
        )
        .unwrap();
        assert!(res["result"]["contents"][0]["text"]
            .as_str()
            .unwrap()
            .contains("function bsx.on("));
    }
}
