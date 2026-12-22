//! The port plan: turns a port scan into features (one `require()` each), the feature table AGENTS.md asks
//! for, C++ code for each feature, a hand-off prompt for an AI coding agent, and the enrollment.

use std::collections::BTreeMap;

use serde::{Deserialize, Serialize};

use crate::catalog::{Catalog, Id};
use crate::enroll::{self, Mod};
use crate::features::Feature;
use crate::scan::{How, Report};

/// One thing the scan found, with the CDAL ID chosen for it (if any).
#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct Finding {
    /// `file:line`, unique per finding kind.
    pub key: String,
    /// pattern, value or hook.
    pub kind: String,
    pub file: String,
    pub line: usize,
    pub text: String,
    /// The CDAL ID name this finding maps to, if one does.
    pub id: Option<String>,
    /// Other IDs that also share bytes, for the author to choose from.
    pub alternatives: Vec<String>,
    /// verified, resolved or none on the newest build; empty when there's no ID.
    pub status: String,
    /// What to do, in one line.
    pub action: String,
    /// Retired IDs these bytes match, when no live one does: code the current game no longer has, so this part
    /// of the mod is broken on current builds too, not just missing from CDAL.
    #[serde(default)]
    pub retired: Vec<String>,
    /// The function this line is in, when [`link`] found it (for a pattern: the function that scans it).
    #[serde(default)]
    pub via: String,
    /// For a hook: the keys of the patterns and addresses it gets its target from, found by [`link`].
    #[serde(default)]
    pub uses: Vec<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct PlanFeature {
    pub name: String,
    #[serde(default)]
    pub core: bool,
    /// CDAL ID names this feature requires.
    pub ids: Vec<String>,
    /// Finding keys grouped under this feature.
    #[serde(default)]
    pub findings: Vec<String>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct Plan {
    pub mod_name: String,
    #[serde(default)]
    pub author: String,
    /// The CDAL SDK (or checkout) folder, named in the AI prompt so the agent finds AGENTS.md and the headers.
    #[serde(default)]
    pub sdk: String,
    pub features: Vec<PlanFeature>,
    /// Other programs the mod carries or loads (the scan's `binaries`), and where the author said each one's
    /// source is. The agent ports each with source in the same job and leaves the rest off.
    #[serde(default)]
    pub parts: Vec<Part>,
}

/// One other program the mod carries or loads, by file name, and its source folder ("" when the author has none).
#[derive(Debug, Clone, Serialize, Deserialize, PartialEq)]
pub struct Part {
    pub name: String,
    #[serde(default)]
    pub source: String,
}

/// Where a part's source goes in the work copy, relative to it: `parts/<file name without extension>`.
pub fn part_folder(name: &str) -> String {
    let stem = std::path::Path::new(name)
        .file_stem()
        .map(|s| s.to_string_lossy().to_string())
        .unwrap_or_else(|| name.to_string());
    let safe: String = stem
        .chars()
        .map(|c| if c.is_ascii_alphanumeric() || c == '-' || c == '_' { c } else { '_' })
        .collect();
    format!("parts/{}", if safe.is_empty() { "part".into() } else { safe })
}

/// Where a part's source is in the work copy: its own path when it sits inside the mod's folder (the copy has
/// it already), else [`part_folder`].
pub fn part_location(mod_root: &str, p: &Part) -> String {
    let src = std::path::Path::new(p.source.trim());
    match src.strip_prefix(mod_root) {
        Ok(r) if !r.as_os_str().is_empty() => r.to_string_lossy().replace('\\', "/"),
        _ => part_folder(&p.name),
    }
}

/// The scan report of a part's source, as the copy names it.
pub fn part_scan_file(name: &str) -> String {
    format!("cdal-port-scan-{}.md", part_folder(name).trim_start_matches("parts/"))
}

/// The other programs the scan found, one per program: its file name ("" when the scan couldn't name it) and
/// where it showed.
pub fn programs(rep: &Report) -> Vec<(String, Vec<String>)> {
    crate::scan::binary_groups(&rep.binaries)
        .into_iter()
        .filter(|(g, _)| *g == "part")
        .map(|(_, bs)| {
            let at = bs
                .iter()
                .map(|b| if b.line == 0 { b.file.clone() } else { format!("{}:{}", b.file, b.line) })
                .collect();
            (bs[0].name.clone(), at)
        })
        .collect()
}

/// The ID a pattern stands for, and the other live IDs that share its bytes. A pattern names an address, so
/// an `offset` ID (a struct offset read out of the same instruction) is only chosen when no address ID fits;
/// when the only address ID is retired, the pattern is code the game no longer has and the offsets are just
/// alternatives (`None` here, and [`findings`] lists the retired ID).
fn best_id(h: &crate::scan::PatternHit) -> (Option<String>, Vec<String>) {
    let live: Vec<_> = h.matches.iter().filter(|m| !m.retired).collect();
    let addr: Vec<_> = live.iter().filter(|m| m.kind != "offset").copied().collect();
    let gone_addr = h.matches.iter().any(|m| m.retired && m.kind != "offset");
    let pool = if !addr.is_empty() {
        addr
    } else if gone_addr {
        vec![]
    } else {
        live.clone()
    };
    let best = if let Some(same) = pool.iter().find(|m| m.how == How::Same) {
        Some(same.name.clone())
    } else if pool.len() > 1 {
        let mut distinct_vals: std::collections::BTreeSet<&str> = std::collections::BTreeSet::new();
        for m in &pool {
            if let Some(v) = m.value.as_deref() {
                distinct_vals.insert(v);
            }
        }
        if distinct_vals.len() >= 2 || distinct_vals.is_empty() {
            None
        } else {
            pool.first().map(|m| m.name.clone())
        }
    } else {
        pool.first().map(|m| m.name.clone())
    };
    let alts = live
        .iter()
        .map(|m| m.name.clone())
        .filter(|n| Some(n) != best.as_ref())
        .collect();
    (best, alts)
}

fn status_of(cat: &Catalog, name: &str) -> String {
    let latest = cat.latest().map(|b| b.build.as_str()).unwrap_or("");
    cat.by_name(name)
        .and_then(|s| s.value_on(latest))
        .map(|v| v.status.clone())
        .unwrap_or_else(|| "none".into())
}

/// Every finding of a scan, with an ID chosen where one fits.
pub fn findings(cat: &Catalog, rep: &Report) -> Vec<Finding> {
    let mut out = Vec::new();
    for h in &rep.patterns {
        let (id, alternatives) = best_id(h);
        let retired: Vec<String> = if id.is_none() {
            h.matches
                .iter()
                .filter(|m| m.retired && m.kind != "offset")
                .chain(h.matches.iter().filter(|m| m.retired && m.kind == "offset"))
                .map(|m| m.name.clone())
                .collect()
        } else {
            vec![]
        };
        let action = match (&id, retired.first(), alternatives.is_empty()) {
            (Some(_), _, _) => "Replace the pattern with this ID; check the mod's own offset against the ID's recipe.".into(),
            (None, Some(r), _) => format!(
                "These bytes are code the current game no longer has: CDAL retired {r} because of that, so this part of the mod \
                 doesn't work on current builds either. Its description says where the code went and what to use instead."
            ),
            (None, None, false) => {
                "This pattern partially overlaps several different CDAL IDs; check docs/reference/ids.md before choosing one.".into()
            }
            (None, None, true) => {
                "No CDAL ID has these bytes: request one if other mods could use it, else put it in the site pack.".into()
            }
        };
        out.push(Finding {
            key: format!("p:{}:{}", h.file, h.line),
            kind: "pattern".into(),
            file: h.file.clone(),
            line: h.line,
            text: h.pattern.clone(),
            status: id.as_deref().map(|n| status_of(cat, n)).unwrap_or_default(),
            id,
            alternatives,
            action,
            retired,
            via: String::new(),
            uses: vec![],
        });
    }
    // One finding per line for values: the newest build's match.
    let mut by_line: BTreeMap<(String, usize), Vec<&crate::scan::ValueHit>> = BTreeMap::new();
    for v in &rep.values {
        by_line.entry((v.file.clone(), v.line)).or_default().push(v);
    }
    for ((file, line), vs) in by_line {
        let mut ids: Vec<String> = Vec::new();
        for v in &vs {
            if !ids.contains(&v.name) {
                ids.push(v.name.clone());
            }
        }
        let id = ids.first().cloned();
        out.push(Finding {
            key: format!("v:{file}:{line}"),
            kind: "value".into(),
            file: file.clone(),
            line,
            text: vs[0].text.clone(),
            status: id.as_deref().map(|n| status_of(cat, n)).unwrap_or_default(),
            alternatives: ids.into_iter().skip(1).collect(),
            id,
            action: format!(
                "A hardcoded address: it equals this ID on build {}. Use the ID instead.",
                vs[0].build
            ),
            retired: vec![],
            via: String::new(),
            uses: vec![],
        });
    }
    for h in &rep.hooks {
        out.push(Finding {
            key: format!("h:{}:{}", h.file, h.line),
            kind: "hook".into(),
            file: h.file.clone(),
            line: h.line,
            text: h.text.clone(),
            id: None,
            alternatives: vec![],
            status: String::new(),
            action: format!("{}: {}", h.what, h.action),
            retired: vec![],
            via: String::new(),
            uses: vec![],
        });
    }
    out
}

const NOT_FUNCTIONS: &[&str] = &[
    "if",
    "for",
    "while",
    "switch",
    "return",
    "catch",
    "sizeof",
    "else",
    "do",
    "decltype",
    "alignof",
    "static_assert",
    "__except",
    "__try",
    "defined",
];

/// The name of the function a line is in: the nearest definition header above it (C/C++ shapes).
fn function_at(lines: &[&str], line: usize) -> Option<(String, usize)> {
    static HEAD: std::sync::OnceLock<regex::Regex> = std::sync::OnceLock::new();
    let head = HEAD.get_or_init(|| {
        regex::Regex::new(r"^[A-Za-z_][\w:<>,*&\s~]*?\b([A-Za-z_]\w*)\s*\([^;{}=]*\)\s*(?:const\s*)?(?:noexcept\s*)?(?:->\s*[\w:<>*&]+\s*)?\{?\s*(?://.*)?$").unwrap()
    });
    let mut i = line.min(lines.len());
    while i > 0 {
        i -= 1;
        // A header split over several lines: join back to the line with its '('.
        let bal = |t: &str| t.matches('(').count() as i64 - t.matches(')').count() as i64;
        let mut joined = lines[i].trim().to_string();
        let mut j = i;
        while bal(&joined) < 0 && j > 0 && i - j < 8 {
            j -= 1;
            joined = format!("{} {joined}", lines[j].trim());
        }
        let l = joined.as_str();
        if let Some(c) = head.captures(l) {
            let name = c[1].to_string();
            if NOT_FUNCTIONS.contains(&name.as_str()) {
                continue;
            }
            let opens = l.ends_with('{') || lines.get(i + 1).is_some_and(|n| n.trim_start().starts_with('{'));
            if opens {
                return Some((name, i));
            }
        }
    }
    None
}

/// The name a pattern or address outside any function is declared under: `kApply` in
/// `static const char* kApply = "48 8B ..."` (also with the text on the next line), `constexpr char kApply[] = "..."`,
/// `Pattern kApply{"..."}`, `uintptr_t gApply = FindPattern("...")` and `#define APPLY_PATTERN "..."`.
fn declared_name(lines: &[&str], idx: usize) -> Option<String> {
    static DECL: std::sync::OnceLock<regex::Regex> = std::sync::OnceLock::new();
    static DEFINE: std::sync::OnceLock<regex::Regex> = std::sync::OnceLock::new();
    let decl = DECL.get_or_init(|| {
        regex::Regex::new(r"([A-Za-z_]\w*)\s*(?:\[\s*\w*\s*\])?\s*(?:=\s*(?:[A-Za-z_][\w:<>]*\s*[({]\s*)?|\{\s*)$").unwrap()
    });
    let define = DEFINE.get_or_init(|| regex::Regex::new(r"^\s*#\s*define\s+([A-Za-z_]\w*)\s*\(?\s*$").unwrap());
    let line = lines.get(idx)?;
    let mut before = line.split('"').next().unwrap_or(line).trim_end().to_string();
    if before.trim().is_empty() || before.trim() == "(" {
        // The text is on its own line: the declaration ends the line above.
        let mut i = idx;
        while i > 0 && idx - i < 3 {
            i -= 1;
            let l = lines[i].trim_end().trim_end_matches('\\').trim_end();
            if l.trim().is_empty() {
                continue;
            }
            if l.contains('"') {
                // An earlier piece of the same text (a pattern split over lines): keep looking above it.
                let b = l.split('"').next().unwrap_or(l).trim_end();
                if b.trim().is_empty() {
                    continue;
                }
                before = b.to_string();
            } else {
                before = l.to_string();
            }
            break;
        }
    }
    let name = define
        .captures(&before)
        .or_else(|| decl.captures(&before))
        .map(|c| c[1].to_string())?;
    (name.len() >= 3 && !NOT_FUNCTIONS.contains(&name.as_str()) && name != "return").then_some(name)
}

/// Connects each hook call to the patterns and hardcoded addresses it gets its target from: the ones in the
/// same function, in a function it calls by name (`target = ScanForX(); create_mid(target, ...)`), or declared
/// outside any function under a name the hook's function uses (`static const char* kApply = "..."`, then
/// `FindPattern(kApply)`). Fills `via` and `uses`. Text matching only, so a link is a good guess, not proof.
pub fn link(root: &std::path::Path, fs: &mut [Finding]) {
    let mut files: BTreeMap<String, Option<String>> = BTreeMap::new();
    for f in fs.iter() {
        files.entry(f.file.clone()).or_insert_with(|| {
            std::fs::read_to_string(if root.is_file() {
                root.to_path_buf()
            } else {
                root.join(&f.file)
            })
            .ok()
        });
    }
    for f in fs.iter_mut() {
        if let Some(Some(t)) = files.get(&f.file) {
            let lines: Vec<&str> = t.lines().collect();
            if let Some((name, _)) = function_at(&lines, f.line.saturating_sub(1)) {
                f.via = name;
            }
        }
    }
    let call = regex::Regex::new(r"\b([A-Za-z_]\w*)\s*\(").unwrap();
    let word = regex::Regex::new(r"\b[A-Za-z_]\w*\b").unwrap();
    let sources: Vec<(String, String, String)> = fs
        .iter()
        .filter(|f| f.kind != "hook" && !f.via.is_empty())
        .map(|f| (f.key.clone(), f.file.clone(), f.via.clone()))
        .collect();
    // Patterns and addresses outside any function (a list of constants, often in a header), by declared name.
    let named: Vec<(String, String)> = fs
        .iter()
        .filter(|f| f.kind != "hook" && f.via.is_empty())
        .filter_map(|f| {
            let t = files.get(&f.file)?.as_ref()?;
            let lines: Vec<&str> = t.lines().collect();
            Some((f.key.clone(), declared_name(&lines, f.line.saturating_sub(1))?))
        })
        .collect();
    let hook_lines: Vec<(String, usize)> = fs
        .iter()
        .filter(|f| f.kind == "hook")
        .map(|f| (f.file.clone(), f.line))
        .collect();
    for f in fs.iter_mut().filter(|f| f.kind == "hook") {
        let Some(Some(t)) = files.get(&f.file) else { continue };
        let lines: Vec<&str> = t.lines().collect();
        let Some((name, start)) = function_at(&lines, f.line.saturating_sub(1)) else {
            continue;
        };
        let end = f.line.min(lines.len());
        let called_direct: std::collections::BTreeSet<String> = lines[start..end]
            .iter()
            .flat_map(|l| call.captures_iter(l).map(|c| c[1].to_string()).collect::<Vec<_>>())
            .collect();
        // Names the hook call's own line uses, and the lines that set a variable it passes
        // (`addr = FindPattern(kApply);` further up). When those name no pattern: the lines since the hook call
        // before it in the function, then every line of the function up to the hook.
        let mut by_name: Vec<String> = Vec::new();
        if !named.is_empty() {
            let words = |ls: &[&str]| -> std::collections::BTreeSet<String> {
                ls.iter()
                    .filter(|l| !l.trim_start().starts_with("//"))
                    .flat_map(|l| word.find_iter(l).map(|m| m.as_str().to_string()).collect::<Vec<_>>())
                    .collect()
            };
            let prev = hook_lines
                .iter()
                .filter(|(file, l)| file == &f.file && *l > start && *l < f.line)
                .map(|(_, l)| *l)
                .max()
                .unwrap_or(start);
            let on_line = words(&lines[end.saturating_sub(1)..end]);
            let mut near = on_line.clone();
            for v in &on_line {
                let set = regex::Regex::new(&format!(r"\b{}\s*=[^=]", regex::escape(v))).unwrap();
                for l in &lines[start..end] {
                    if set.is_match(l) {
                        near.extend(words(&[*l]));
                    }
                }
            }
            let pick = |ws: &std::collections::BTreeSet<String>| -> Vec<String> {
                named.iter().filter(|(_, n)| ws.contains(n)).map(|(k, _)| k.clone()).collect()
            };
            by_name = pick(&near);
            if by_name.is_empty() {
                by_name = pick(&words(&lines[prev.min(end)..end]));
            }
            if by_name.is_empty() {
                by_name = pick(&words(&lines[start..end]));
            }
        }
        let mut direct: Vec<String> = by_name;
        for (k, file, via) in &sources {
            if ((via == &name && file == &f.file) || (via != &name && called_direct.contains(via))) && !direct.contains(k) {
                direct.push(k.clone());
            }
        }
        if !direct.is_empty() {
            f.uses = direct;
            continue;
        }
        // A helper that takes the target as an argument (`InstallMidHook(ScanForX(), ...)`): what its callers
        // call on the same line or just before it.
        let mut called = std::collections::BTreeSet::new();
        let call_of = regex::Regex::new(&format!(r"\b{}\s*\(", regex::escape(&name))).unwrap();
        for t2 in files.values().flatten() {
            let l2: Vec<&str> = t2.lines().collect();
            for (n, l) in l2.iter().enumerate() {
                if !call_of.is_match(l) || l.trim_start().starts_with("//") {
                    continue;
                }
                if let Some((caller, s2)) = function_at(&l2, n) {
                    if caller == name {
                        continue;
                    }
                    for l in &l2[s2.max(n.saturating_sub(3))..=n] {
                        called.extend(call.captures_iter(l).map(|c| c[1].to_string()));
                    }
                    // Variables passed in, and what set them earlier in the caller (`t = ScanForX();`).
                    let args = &l[call_of.find(l).map(|m| m.end()).unwrap_or(0)..];
                    for v in word.find_iter(args).map(|m| m.as_str()) {
                        let set = regex::Regex::new(&format!(r"\b{}\s*=\s*([A-Za-z_][\w:]*)\s*\(", regex::escape(v))).unwrap();
                        for l in &l2[s2..n] {
                            if let Some(c) = set.captures(l) {
                                called.insert(c[1].rsplit("::").next().unwrap_or(&c[1]).to_string());
                            }
                        }
                    }
                }
            }
        }
        f.uses = sources
            .iter()
            .filter(|(_, file, via)| (via == &name && file == &f.file) || (via != &name && called.contains(via)))
            .map(|(k, _, _)| k.clone())
            .collect();
    }
}

/// [`findings`] with [`link`] applied, reading the files under `root`.
pub fn findings_linked(cat: &Catalog, rep: &Report, root: &std::path::Path) -> Vec<Finding> {
    let mut fs = findings(cat, rep);
    link(root, &mut fs);
    fs
}

fn file_feature_name(file: &str) -> String {
    let stem = file.rsplit('/').next().unwrap_or(file);
    let stem = stem.split('.').next().unwrap_or(stem);
    let words: String = stem
        .chars()
        .map(|c| if c == '_' || c == '-' { ' ' } else { c })
        .collect::<String>()
        .split_whitespace()
        .collect::<Vec<_>>()
        .join(" ");
    let mut c = words.chars();
    match c.next() {
        Some(f) => f.to_uppercase().collect::<String>() + c.as_str(),
        None => "Feature".into(),
    }
}

/// A first grouping for the author to adjust: the findings of each source file form one feature.
pub fn auto_features(fs: &[Finding]) -> Vec<PlanFeature> {
    // A pattern or address a hook gets its target from belongs to that hook's feature.
    let mut owner: BTreeMap<&str, &str> = BTreeMap::new();
    for h in fs.iter().filter(|f| f.kind == "hook") {
        for k in &h.uses {
            owner.entry(k.as_str()).or_insert(h.file.as_str());
        }
    }
    let mut by_file: BTreeMap<&str, PlanFeature> = BTreeMap::new();
    for f in fs {
        let file = owner.get(f.key.as_str()).copied().unwrap_or(f.file.as_str());
        let pf = by_file.entry(file).or_insert_with(|| PlanFeature {
            name: file_feature_name(file),
            core: false,
            ids: vec![],
            findings: vec![],
        });
        pf.findings.push(f.key.clone());
        if let Some(id) = &f.id {
            if !pf.ids.contains(id) {
                pf.ids.push(id.clone());
            }
        }
    }
    let mut v: Vec<PlanFeature> = by_file
        .into_values()
        .filter(|f| !f.ids.is_empty() || !f.findings.is_empty())
        .collect();
    // Names must be unique for the enrollment.
    let mut seen: BTreeMap<String, usize> = BTreeMap::new();
    for f in v.iter_mut() {
        let n = seen.entry(f.name.to_lowercase()).or_default();
        *n += 1;
        if *n > 1 {
            f.name = format!("{} {}", f.name, n);
        }
    }
    v
}

pub fn ident(name: &str) -> String {
    let mut s: String = name
        .chars()
        .map(|c| {
            if c.is_ascii_alphanumeric() {
                c.to_ascii_lowercase()
            } else {
                '_'
            }
        })
        .collect();
    while s.contains("__") {
        s = s.replace("__", "_");
    }
    let s = s.trim_matches('_').to_string();
    if s.is_empty() || s.starts_with(|c: char| c.is_ascii_digit()) {
        format!("f_{s}")
    } else {
        s
    }
}

fn cpp_type(t: &str) -> &'static str {
    match t {
        "u8" => "std::uint8_t",
        "u16" => "std::uint16_t",
        "u32" => "std::uint32_t",
        "u64" => "std::uint64_t",
        "i8" => "std::int8_t",
        "i16" => "std::int16_t",
        "i32" => "std::int32_t",
        "i64" => "std::int64_t",
        "f32" => "float",
        "f64" => "double",
        "bool" => "bool",
        "void" => "void",
        _ => "void*",
    }
}

/// `using XFn = R (*)(A, B, ...);` and the detour, from the ID's checked prototype; `None` without one.
pub fn function_signature(s: &Id) -> Option<(String, Vec<(String, String)>)> {
    let p = s.prototype.as_ref()?;
    let ret = cpp_type(p.get("return_type")?.as_str()?).to_string();
    let args = p
        .get("arguments")?
        .as_array()?
        .iter()
        .enumerate()
        .map(|(i, a)| {
            let t = cpp_type(a.get("type").and_then(|t| t.as_str()).unwrap_or("ptr")).to_string();
            let n = a
                .get("name")
                .and_then(|n| n.as_str())
                .map(ident)
                .unwrap_or_else(|| format!("a{i}"));
            (t, n)
        })
        .collect();
    Some((ret, args))
}

/// C++ for one feature: one `require()`, then a hook, mid hook or read per ID, following PORTING.md.
pub fn feature_cpp(cat: &Catalog, mod_name: &str, f: &PlanFeature) -> String {
    let fid = ident(&f.name);
    let mut globals = String::new();
    let mut body = String::new();
    let ids: Vec<&Id> = f.ids.iter().filter_map(|n| cat.by_name(n)).collect();
    for s in &ids {
        let short = s.short_cpp();
        let var = ident(&s.name.replace("::", "_"));
        match s.kind.as_str() {
            "function" => {
                let fn_t = format!("{}Fn", var);
                match function_signature(s) {
                    Some((ret, args)) => {
                        let types: Vec<&str> = args.iter().map(|(t, _)| t.as_str()).collect();
                        let params: Vec<String> = args.iter().map(|(t, n)| format!("{t} {n}")).collect();
                        let names: Vec<&str> = args.iter().map(|(_, n)| n.as_str()).collect();
                        globals += &if s.prototype.as_ref().is_some_and(|p| p["from_code"] == true) {
                            format!("// {short}: argument list read from the game's code. Only the number of arguments and the float positions are proven;\n// see docs/reference/ids.md for the builds.\n")
                        } else {
                            format!("// {short}: prototype checked on the builds listed in docs/reference/ids.md.\n")
                        };
                        globals += &format!("using {fn_t} = {ret} (*)({});\n", types.join(", "));
                        globals += &format!("static cdal::hooks::FunctionHook<{fn_t}> g_{var};\n");
                        globals += &format!("static {ret} on_{var}({}) {{\n", params.join(", "));
                        globals += "    // Your change goes here. Pass every argument on.\n";
                        let call = format!("g_{var}.original()({})", names.join(", "));
                        globals += &if ret == "void" {
                            format!("    {call};\n}}\n\n")
                        } else {
                            format!("    return {call};\n}}\n\n")
                        };
                    }
                    None => {
                        globals += &format!(
                            "// {short}: no checked prototype yet. Copy the argument list from the ID's description in\n// docs/reference/ids.md and from the mod's old hook; forward every argument.\nusing {fn_t} = void* (*)(void*);\nstatic cdal::hooks::FunctionHook<{fn_t}> g_{var};\nstatic void* on_{var}(void* a0) {{ return g_{var}.original()(a0); }}\n\n"
                        );
                    }
                }
                body += &format!(
                    "    if (!g_{var}.install(ids::{short}, &on_{var}, {{\"{mod_name}\", 0}}, &err)) {{\n        log(\"{name} off: %s\", err.c_str());  // names the other mod on a conflict\n        return;\n    }}\n",
                    name = f.name
                );
            }
            "code" => {
                globals += &format!("static cdal::hooks::MidHook g_{var};  // {short}: read its description for the registers\n");
                body += &format!(
                    "    g_{var} = cdal::hooks::MidHook::create(ids::{short}, [](cdal_context& ctx) {{\n        // ctx.rax, ctx.rcx ... as the ID's description names them\n    }}, {{\"{mod_name}\", 0}}, &err);\n    if (!g_{var}) {{\n        log(\"{name} off: %s\", err.c_str());\n        return;\n    }}\n",
                    name = f.name
                );
            }
            "data" => {
                body += &format!("    auto* {var} = cdal::ptr<void*>(ids::{short});  // dereference as its description says\n");
            }
            "offset" => {
                body += &format!("    const auto {var} = *cdal::value(ids::{short});  // a struct field offset\n");
            }
            "vtable" => {
                body += &format!("    auto* {var} = cdal::ptr<void*>(ids::{short});  // the class's vtable\n");
            }
            _ => {
                body += &format!("    const auto {var} = cdal::address(ids::{short});\n");
            }
        }
    }
    let list: Vec<String> = ids.iter().map(|s| format!("ids::{}", s.short_cpp())).collect();
    let mut out = String::new();
    out += &format!("// ---- {} ----\n", f.name);
    out += &globals;
    out += &format!("static void install_{fid}() {{\n    std::string missing, err;\n");
    if list.is_empty() {
        out += "    // No CDAL ID yet: map this feature's addresses first (an ID, a request or the site pack).\n";
    } else {
        out += &format!("    if (!cdal::require({{{}}}, &missing)) {{\n", list.join(", "));
        out += &format!(
            "        log(\"{} off on CDAL %s: %s\", cdal::build().c_str(), missing.c_str());\n        return;\n    }}\n",
            f.name
        );
    }
    out += &body;
    out += "}\n";
    out
}

#[derive(Debug, Clone, Serialize)]
pub struct Rendered {
    /// The plan as Markdown: feature table, then what needs a decision.
    pub markdown: String,
    /// C++ for every feature.
    pub cpp: String,
    /// A prompt to paste into an AI coding agent.
    pub agent_prompt: String,
    pub enrollment: Mod,
    pub enrollment_errors: Vec<String>,
}

/// What the agent writes at the end of a port, for Check to read (AGENTS.md, "How to work").
pub const HANDOVER_FILE: &str = "cdal-port-handover.md";
/// The descriptions of only the IDs in the plan, so the agent needn't read all of docs/reference/ids.md.
pub const IDS_FILE: &str = "cdal-port-ids.md";

/// cdal-port-ids.md: each ID the plan names, with its kind, its status on the newest build and its description.
pub fn ids_markdown(cat: &Catalog, plan: &Plan) -> String {
    let latest = cat.latest().map(|b| b.build.clone()).unwrap_or_default();
    let mut names: Vec<&str> = Vec::new();
    for f in &plan.features {
        for i in &f.ids {
            if !names.contains(&i.as_str()) {
                names.push(i);
            }
        }
    }
    let mut out = vec![
        format!("# The CDAL IDs in the plan for {}", plan.mod_name),
        String::new(),
        format!("Written by CDAL Studio. Statuses are for game build {latest}; docs/reference/ids.md in the SDK has every ID."),
        String::new(),
    ];
    if names.is_empty() {
        out.push("The plan names no IDs yet.".into());
    }
    for n in names {
        match cat.by_name(n) {
            Some(x) => {
                let status = if x.retired {
                    "retired".to_string()
                } else {
                    x.value_on(&latest).map(|v| v.status.clone()).unwrap_or_else(|| "none".into())
                };
                out.push(format!("## {} (id {}, {})", x.name, x.id, x.kind));
                out.push(String::new());
                out.push(format!("`{}` / `{}`. Status on {latest}: {status}.", x.cpp, x.c));
                out.push(String::new());
                out.push(x.description.clone());
            }
            None => out.push(format!("## {n}

Not in this ID list.")),
        }
        out.push(String::new());
    }
    out.join("\n")
}

pub fn render(cat: &Catalog, rep: &Report, plan: &Plan) -> Rendered {
    let fs = findings(cat, rep);
    let by_key: BTreeMap<&str, &Finding> = fs.iter().map(|f| (f.key.as_str(), f)).collect();
    let latest = cat.latest().map(|b| b.build.clone()).unwrap_or_default();
    let mut md = vec![
        format!("# Porting {} to CDAL", plan.mod_name),
        String::new(),
        format!(
            "Written by CDAL Studio from a scan of `{}` ({} files). Statuses are for game build {latest}. Follow docs/agents/PORTING.md; the rules are in AGENTS.md.",
            rep.root, rep.files
        ),
        String::new(),
        "## Features".into(),
        String::new(),
        "| Feature | Where | Address | CDAL ID | Status |".into(),
        "|---|---|---|---|---|".into(),
    ];
    let mut asks: Vec<String> = Vec::new();
    for f in &plan.features {
        let core = if f.core { " (core)" } else { "" };
        let mut rows = 0;
        for k in &f.findings {
            let Some(x) = by_key.get(k.as_str()) else { continue };
            let what = match x.kind.as_str() {
                "pattern" => format!("pattern `{}`", crate::text::take_chars(&x.text, 40)),
                "value" => "hardcoded address".into(),
                _ => crate::text::take_chars(&x.action, 60),
            };
            let id = x.id.as_deref().map(|i| format!("`{i}`")).unwrap_or_else(|| {
                if x.kind == "hook" {
                    "(hook call)".into()
                } else {
                    "**none**".into()
                }
            });
            md.push(format!(
                "| {}{} | `{}:{}` | {} | {} | {} |",
                f.name,
                core,
                x.file,
                x.line,
                what,
                id,
                if x.status.is_empty() { "-" } else { &x.status }
            ));
            rows += 1;
            if x.kind == "pattern" && x.id.is_none() {
                if let Some(r) = x.retired.first() {
                    asks.push(format!("`{}:{}` ({}): gone from the game. These bytes match the retired ID `{r}`: the current game no longer has this code, so this part of the mod is broken on current builds too. Read `{r}` in docs/reference/ids.md for where the code went and what to use instead; don't port the pattern.", x.file, x.line, f.name));
                } else if !x.alternatives.is_empty() {
                    let shown: Vec<&str> = x.alternatives.iter().take(5).map(String::as_str).collect();
                    let list = if x.alternatives.len() > 5 {
                        format!("{}, ...", shown.join(", "))
                    } else {
                        shown.join(", ")
                    };
                    asks.push(format!("`{}:{}` ({}): partially overlaps several CDAL IDs ({list}); check docs/reference/ids.md before choosing one, or request an ID / add it to the site pack if none fits.", x.file, x.line, f.name));
                } else {
                    asks.push(format!("`{}:{}` ({}): not in CDAL yet. Request an ID (docs/guides/REQUEST_IDS.md) if other mods could use it, else add it to the site pack (docs/guides/PACKS.md).", x.file, x.line, f.name));
                }
            }
            if x.status == "none" {
                asks.push(format!(
                    "`{}:{}` ({}): {} has no value on {latest}; keep the feature and let require() switch it off.",
                    x.file,
                    x.line,
                    f.name,
                    x.id.as_deref().unwrap_or("?")
                ));
            }
        }
        for id in f.ids.iter().filter(|i| {
            !f.findings
                .iter()
                .any(|k| by_key.get(k.as_str()).is_some_and(|x| x.id.as_deref() == Some(i.as_str())))
        }) {
            md.push(format!(
                "| {}{} | (added) | | `{id}` | {} |",
                f.name,
                core,
                status_of(cat, id)
            ));
            rows += 1;
        }
        if rows == 0 {
            md.push(format!("| {}{} | | | | |", f.name, core));
        }
    }
    let grouped: std::collections::HashSet<&str> = plan
        .features
        .iter()
        .flat_map(|f| f.findings.iter().map(String::as_str))
        .collect();
    let loose: Vec<&Finding> = fs.iter().filter(|f| !grouped.contains(f.key.as_str())).collect();
    md.push(String::new());
    if !loose.is_empty() {
        md.push("## Not in a feature yet".into());
        md.push(String::new());
        for x in &loose {
            md.push(format!("- `{}:{}` {}: {}", x.file, x.line, x.kind, x.action));
        }
        md.push(String::new());
    }
    if !rep.game_check {
        asks.push("Add the CrimsonDesert.exe process check (`in_game_process()`, PORTING.md step 3).".into());
    }
    if !rep.hooks.is_empty() {
        asks.push(format!("Move {} hook/patch call(s) to `cdal::hooks` with owner \"{}\" (recipes 1-3), then remove MinHook/SafetyHook/Detours from the build.", rep.hooks.len(), plan.mod_name));
    }
    let progs = programs(rep);
    if !progs.is_empty() {
        md.push("## Other programs this mod carries or loads".into());
        md.push(String::new());
        md.push("Each one is a mod of its own (PORTING.md recipe 12). Port each from its own source in this job, or leave it out of the build, remove the code that loads it, and list its features as off in cdal-port-handover.md. Never feed CDAL addresses into an unported program, patch its exe check or write into its memory.".into());
        md.push(String::new());
        for (name, at) in &progs {
            let label = if name.is_empty() { "A program the scan couldn't name".to_string() } else { format!("`{name}`") };
            let src = plan.parts.iter().find(|p| !name.is_empty() && p.name.eq_ignore_ascii_case(name));
            let what = match src {
                Some(p) if !p.source.trim().is_empty() => format!(
                    "its source is in `{}/` in this copy, and its scan in `{}`. Port it in this job, with its own features, and build it from that source instead of carrying the old file.",
                    part_location(&rep.root, p),
                    part_scan_file(name)
                ),
                _ => "no source. Leave it out of the build and remove the code that loads it; its features are off, and the handover says so.".into(),
            };
            md.push(format!("- {label} (`{}`): {what}", at.join("`, `")));
        }
        md.push(String::new());
    }
    asks.extend(
        crate::scan::binary_asks(&rep.binaries)
            .into_iter()
            .filter(|a| !a.starts_with("the mod uses "))
            .map(|a| {
                let mut c = a.chars();
                c.next().map(|f| f.to_uppercase().collect::<String>() + c.as_str()).unwrap_or_default() + "."
            }),
    );
    if !asks.is_empty() {
        md.push("## Needs a decision or a request".into());
        md.push(String::new());
        md.extend(asks.iter().map(|a| format!("- {a}")));
        md.push(String::new());
    }
    let cpp: Vec<String> = plan.features.iter().map(|f| feature_cpp(cat, &plan.mod_name, f)).collect();
    let cpp = format!(
        "// Generated by CDAL Studio for {}: one install_<feature>() per feature, each with one require().\n// Call each from the worker thread after cdal::init() succeeds (PORTING.md steps 3 and 5).\n#define CDAL_SHARED\n#include <cdal/cdal.hpp>\n#include <cdal/hooks.hpp>\n#include <cdal/ids.hpp>\n#include <cstdint>\n#include <string>\nnamespace ids = cdal::ids;\nvoid log(const char* fmt, ...);  // the mod's own logger\n\n{}",
        plan.mod_name,
        cpp.join("\n")
    );
    let enrollment = Mod {
        name: plan.mod_name.clone(),
        author: plan.author.clone(),
        features: plan
            .features
            .iter()
            .filter(|f| !f.ids.is_empty())
            .map(|f| Feature {
                name: f.name.clone(),
                ids: f.ids.clone(),
                core: f.core,
                at: None,
            })
            .collect(),
        ..Default::default()
    };
    let enrollment_errors = enroll::validate(cat, &enroll::slug(&plan.mod_name), &enrollment);
    let sdk_line = if plan.sdk.trim().is_empty() {
        "The CDAL SDK isn't set: ask me where it is (CDAL-SDK-<version>.zip from the CDAL releases, unzipped) before you start.".to_string()
    } else {
        format!("The CDAL SDK is at {}: AGENTS.md, docs/ and include/ are there; link lib/cdal.lib from it.", plan.sdk.trim())
    };
    let agent_prompt = [
        format!("Port the mod in this folder ({}) to CDAL.", rep.root),
        sdk_line,
        "1. Read AGENTS.md from the CDAL SDK first and follow its rules; then follow docs/agents/PORTING.md steps 2 to 8. Search docs/agents/API.md for the function you need instead of reading it whole.".into(),
        "2. Use the plan in cdal-port-plan.md: it groups the mod's addresses into features and names the CDAL ID for each. Each feature gets exactly one cdal::require() with all its IDs, and switches off alone, with a log line, when it fails.".into(),
        "3. Before you edit, list every program the mod builds, carries or loads: the plan's \"Other programs\" section, and anything else you find (a bundled .asi or DLL, LoadLibrary, an embedded resource). Port each one from its own source, or leave it out of the build and report it as not ported. Never feed CDAL addresses into an unported program, patch its exe check or write into another mod's memory (PORTING.md recipe 12).".into(),
        "4. DllMain ends with the process check and starting the worker thread. Move everything else (file copies, INI reads, LoadLibrary, waits, hooks) into the thread; don't keep it in DllMain.".into(),
        "5. Remove checks of the game exe's hash, version, timestamp or size, and old address tables kept \"for recognition\": CDAL says which game build runs (cdal::build()).".into(),
        format!("6. Hook only through cdal/hooks.hpp with owner \"{}\" and priority 0. Remove MinHook/SafetyHook/Detours when nothing else uses them.", plan.mod_name),
        format!("7. Read the description of every ID you use in {IDS_FILE} (this mod's IDs only; docs/reference/ids.md has all of them) and check it against the old code (registers, offsets, dereferences). Tell me where they disagree."),
        "8. Don't invent addresses. A feature that waits for a CDAL ID or a site pack is not done: switch it off with off() and the reason, so hooks.log shows it, and list it in the handover. A site pack counts only when its pack.json exists and the code opens it.".into(),
        "9. I may not be a programmer. Ask me one question at a time, with numbered choices, and say exactly what to click or type.".into(),
        "10. Build it; if you can't build here, say so.".into(),
        format!("11. At the end, write {HANDOVER_FILE} in this folder with these headings: \"## Verdict\" (one line: Fully ported when every feature is ported in code and `cdal-studio check .` reports no FAIL lines, even when in-game testing still remains for the author, or Partly ported if any feature could not be ported), \"## Works now\", \"## Off until you do something\" (one line per feature: the feature, the reason in one sentence, the one next step), \"## I could not do\" (only unfinished porting work such as a failed build; do not list routine post-port steps the author always performs (testing in game, enrolling via Studio's Enroll tab or `cdal-studio enroll`, or fixes you already completed); write None.), and \"## Done means\" (AGENTS.md's list, each item done, not done or not applicable). Studio's Check page reads this file. Then, if cdal-studio is on this PC, run `cdal-studio check .`, fix what it marks FAIL, and stop."),
    ]
    .join("\n")
        + "\n"
        + &crate::i18n::reply_line();
    Rendered {
        markdown: md.join("\n"),
        cpp,
        agent_prompt,
        enrollment,
        enrollment_errors,
    }
}

#[cfg(test)]
mod tests {
    #[test]
    fn a_struct_offset_does_not_stand_for_a_retired_code_site() {
        use crate::scan::{How, Match, PatternHit};
        let m = |id: u32, name: &str, kind: &str, retired: bool| Match {
            id,
            name: name.into(),
            cpp: String::new(),
            kind: kind.into(),
            how: How::Same,
            offset: 0,
            ops: vec![],
            value: None,
            status: None,
            retired,
        };
        // PSM's stat write: the bytes are retired ID 13's store, and also read StatEntry::Current's offset.
        let h = PatternHit {
            file: "a.cpp".into(),
            line: 1,
            pattern: String::new(),
            matches: vec![
                m(14, "StatEntry::Current", "offset", false),
                m(13, "StatEntry::SetCurrent_Write", "code", true),
            ],
        };
        assert_eq!(super::best_id(&h), (None, vec!["StatEntry::Current".to_string()]));
        // With no address ID at all, an offset ID is still the answer.
        let h = PatternHit {
            matches: vec![m(14, "StatEntry::Current", "offset", false)],
            ..h
        };
        assert_eq!(super::best_id(&h).0.as_deref(), Some("StatEntry::Current"));
    }

    #[test]
    fn link_ties_a_hook_to_the_scan_it_calls() {
        let root = std::env::temp_dir().join(format!("cdal-link-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&root);
        std::fs::create_dir_all(&root).unwrap();
        std::fs::write(
            root.join("scanner.cpp"),
            "uintptr_t ScanForStats() {\n    static constexpr Pat k[] = {\n        {\"primary\", \"48 8B 05 ?? ?? ?? ?? 48 85 C0\", 3},\n    };\n    return Find(k);\n}\n",
        )
        .unwrap();
        std::fs::write(
            root.join("hooks.cpp"),
            "bool InstallMid(const uintptr_t target,\n                const char* name) {\n    auto r = SafetyHookMid::create(reinterpret_cast<void*>(target), Cb);\n    return true;\n}\nbool InstallStats() {\n    const uintptr_t t = ScanForStats();\n    if (!t) return false;\n    return InstallMid(t, \"stats\");\n}\n",
        )
        .unwrap();
        let mk = |key: &str, kind: &str, file: &str, line: usize| Finding {
            key: key.into(),
            kind: kind.into(),
            file: file.into(),
            line,
            text: String::new(),
            id: None,
            alternatives: vec![],
            status: String::new(),
            action: String::new(),
            retired: vec![],
            via: String::new(),
            uses: vec![],
        };
        let mut fs = vec![
            mk("p:scanner.cpp:3", "pattern", "scanner.cpp", 3),
            mk("h:hooks.cpp:3", "hook", "hooks.cpp", 3),
        ];
        link(&root, &mut fs);
        assert_eq!(fs[0].via, "ScanForStats");
        assert_eq!(fs[1].via, "InstallMid", "a header split over two lines");
        assert_eq!(
            fs[1].uses,
            vec!["p:scanner.cpp:3".to_string()],
            "through the caller that passes the target in"
        );
        let feats = auto_features(&fs);
        assert_eq!(feats.len(), 1, "the pattern joins its hook's feature");
        let _ = std::fs::remove_dir_all(&root);
    }

    #[test]
    fn link_ties_a_hook_to_a_pattern_constant_by_name() {
        let root = std::env::temp_dir().join(format!("cdal-link-names-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&root);
        std::fs::create_dir_all(&root).unwrap();
        std::fs::write(
            root.join("patterns.h"),
            "namespace pat {\ninline constexpr char kDamage[] = \"48 8B 05 ?? ?? ?? ?? 48 85 C0\";\nstatic const char* kGear =\n    \"0F B7 C7 66 41 03 C4 66 89 46\";\n#define LANTERN_PATTERN \"F3 0F 10 81 A4 03 00 00\"\nstatic const char* kUnused = \"48 83 EC 28 48 8B 0D\";\n}\n",
        )
        .unwrap();
        std::fs::write(
            root.join("main.cpp"),
            "static bool InstallDamage() {\n    auto addr = FindPattern(pat::kDamage);\n    if (!addr) return false;\n    return MH_CreateHook((void*)addr, &hkDamage, nullptr) == 0;\n}\nstatic bool InstallBoth() {\n    auto gear = FindPattern(pat::kGear);\n    auto lantern = FindPattern(LANTERN_PATTERN);\n    MH_CreateHook((void*)gear, &hkGear, nullptr);\n    MH_CreateHook((void*)lantern, &hkLantern, nullptr);\n    return true;\n}\n",
        )
        .unwrap();
        let mk = |key: &str, kind: &str, file: &str, line: usize| Finding {
            key: key.into(),
            kind: kind.into(),
            file: file.into(),
            line,
            text: String::new(),
            id: None,
            alternatives: vec![],
            status: String::new(),
            action: String::new(),
            retired: vec![],
            via: String::new(),
            uses: vec![],
        };
        let mut fs = vec![
            mk("p:patterns.h:2", "pattern", "patterns.h", 2),
            mk("p:patterns.h:4", "pattern", "patterns.h", 4),
            mk("p:patterns.h:5", "pattern", "patterns.h", 5),
            mk("p:patterns.h:6", "pattern", "patterns.h", 6),
            mk("h:main.cpp:4", "hook", "main.cpp", 4),
            mk("h:main.cpp:9", "hook", "main.cpp", 9),
            mk("h:main.cpp:10", "hook", "main.cpp", 10),
        ];
        link(&root, &mut fs);
        assert_eq!(fs[0].via, "", "a constant outside any function");
        assert_eq!(
            fs[4].uses,
            vec!["p:patterns.h:2".to_string()],
            "the constant its function scans"
        );
        assert_eq!(
            fs[5].uses,
            vec!["p:patterns.h:4".to_string()],
            "the text on the line under its name, through the variable the hook passes"
        );
        assert_eq!(
            fs[6].uses,
            vec!["p:patterns.h:5".to_string()],
            "a #define, and not the first hook's pattern"
        );
        assert!(
            fs.iter().all(|f| !f.uses.contains(&"p:patterns.h:6".to_string())),
            "a constant nothing uses"
        );
        let _ = std::fs::remove_dir_all(&root);
    }

    use super::*;

    #[test]
    fn idents() {
        assert_eq!(ident("Fast travel!"), "fast_travel");
        assert_eq!(ident("3D view"), "f_3d_view");
        assert_eq!(file_feature_name("src/infinite_stamina.cpp"), "Infinite stamina");
    }

    #[test]
    fn renders_a_plan() {
        let cat = Catalog::embedded().unwrap();
        let w = cat.by_name("WorldSystem::sInstance").unwrap();
        let rep = Report {
            root: "x".into(),
            files: 1,
            patterns: vec![crate::scan::PatternHit {
                file: "stamina.cpp".into(),
                line: 3,
                pattern: w.signatures[0].pattern.clone(),
                matches: vec![crate::scan::Match {
                    id: 1,
                    name: w.name.clone(),
                    cpp: w.cpp.clone(),
                    kind: w.kind.clone(),
                    how: How::Same,
                    offset: 0,
                    ops: vec![],
                    value: Some("0x1".into()),
                    status: Some("resolved".into()),
                    retired: false,
                }],
            }],
            game_check: true,
            ..Default::default()
        };
        let fs = findings(&cat, &rep);
        let feats = auto_features(&fs);
        assert_eq!(feats.len(), 1);
        assert_eq!(feats[0].ids, vec!["WorldSystem::sInstance"]);
        let plan = Plan {
            mod_name: "My Mod".into(),
            author: "me".into(),
            sdk: String::new(),
            features: feats,
            parts: vec![],
        };
        let r = render(&cat, &rep, &plan);
        assert!(r.markdown.contains("| Stamina |"));
        assert!(r.cpp.contains("cdal::require({ids::WorldSystem::sInstance}"));
        assert!(r.enrollment_errors.is_empty(), "{:?}", r.enrollment_errors);
        // A function with a checked prototype gets a typed hook.
        let f = cat
            .ids
            .iter()
            .find(|s| s.kind == "function" && s.prototype.is_some() && !s.retired)
            .unwrap();
        let pf = PlanFeature {
            name: "Hook".into(),
            core: false,
            ids: vec![f.name.clone()],
            findings: vec![],
        };
        let code = feature_cpp(&cat, "My Mod", &pf);
        assert!(code.contains("FunctionHook<"));
        assert!(code.contains("{\"My Mod\", 0}"));
    }

    #[test]
    fn a_part_with_source_is_ported_in_the_same_job() {
        let cat = Catalog::embedded().unwrap();
        let rep = crate::scan::scan_plain(&cat, "main.cpp", "void f() { LoadLibraryW(L\"Tiny Core.asi\"); }\n");
        let mut plan = Plan { mod_name: "Ui".into(), author: String::new(), sdk: String::new(), features: vec![], parts: vec![] };
        let md = render(&cat, &rep, &plan).markdown;
        assert!(md.contains("`Tiny Core.asi` (`main.cpp:1`): no source."), "{md}");
        plan.parts.push(Part { name: "Tiny Core.asi".into(), source: "/elsewhere/core".into() });
        let r = render(&cat, &rep, &plan);
        assert!(r.markdown.contains("its source is in `parts/Tiny_Core/` in this copy, and its scan in `cdal-port-scan-Tiny_Core.md`"), "{}", r.markdown);
        assert!(r.agent_prompt.contains(HANDOVER_FILE) && r.agent_prompt.contains(IDS_FILE));
    }

    #[test]
    fn best_id_rejects_ambiguous_partial_overlaps() {
        use crate::scan::{How, Match, PatternHit};
        let mk = |id: u32, name: &str, how: How, value: Option<&str>| Match {
            id,
            name: name.into(),
            cpp: String::new(),
            kind: "function".into(),
            how,
            offset: 0,
            ops: vec![],
            value: value.map(str::to_string),
            status: Some("resolved".into()),
            retired: false,
        };
        let h_ambig = PatternHit {
            file: "a.cpp".into(),
            line: 1,
            pattern: String::new(),
            matches: vec![
                mk(10, "Foo::Bar", How::ModInsideSig, Some("0x1000")),
                mk(20, "Baz::Qux", How::ModInsideSig, Some("0x2000")),
            ],
        };
        assert_eq!(super::best_id(&h_ambig), (None, vec!["Foo::Bar".to_string(), "Baz::Qux".to_string()]));

        // Exact match still wins over partial overlaps.
        let h_exact = PatternHit {
            matches: vec![
                mk(10, "Foo::Bar", How::ModInsideSig, Some("0x1000")),
                mk(20, "Baz::Qux", How::Same, Some("0x2000")),
            ],
            ..h_ambig.clone()
        };
        assert_eq!(super::best_id(&h_exact).0.as_deref(), Some("Baz::Qux"));

        // Partial overlaps agreeing on one address still select it.
        let h_same_addr = PatternHit {
            matches: vec![
                mk(10, "Foo::Bar", How::ModInsideSig, Some("0x1000")),
                mk(20, "Baz::Qux", How::ModInsideSig, Some("0x1000")),
            ],
            ..h_ambig.clone()
        };
        assert_eq!(super::best_id(&h_same_addr).0.as_deref(), Some("Foo::Bar"));

        // render() reports ambiguous partial overlaps accurately instead of claiming "not in CDAL yet".
        let cat = Catalog::embedded().unwrap();
        let rep = Report {
            root: "x".into(),
            files: 1,
            patterns: vec![h_ambig],
            game_check: true,
            ..Default::default()
        };
        let fs = findings(&cat, &rep);
        let plan = Plan {
            mod_name: "My Mod".into(),
            author: String::new(),
            sdk: String::new(),
            features: auto_features(&fs),
            parts: vec![],
        };
        let r = render(&cat, &rep, &plan);
        assert!(r.markdown.contains("partially overlaps several CDAL IDs (Foo::Bar, Baz::Qux)"), "{}", r.markdown);
        assert!(!r.markdown.contains("not in CDAL yet"), "{}", r.markdown);
    }
}
