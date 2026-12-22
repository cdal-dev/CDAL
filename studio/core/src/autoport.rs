//! "Let Studio do the setup": the mechanical part of a port, done in the work copy (see [`crate::workcopy`])
//! so the author's original folder never changes, and the to-do list of what is left.
//!
//! Studio does what has one right answer: `cdal_port.cpp`/`.hpp` (the process check, `cdal::init()` once,
//! a `require()` that logs and a log file), the process check as `DllMain`'s first line, and the CDAL lines
//! in the build (CMake or Visual Studio). Nothing else changes, so the copy still builds and runs like the
//! original.
//!
//! What is left is one item per hook: [`crate::plan::link`] finds the pattern each hook gets its address
//! from, so the item says which CDAL ID replaces it and gives the code for that exact hook. Moving the
//! mod's own logic needs someone who reads it, so Studio shows the code and the author pastes it; a fresh
//! scan ticks the item off once the old hook call and its patterns are gone.

use crate::i18n::tr;
use std::collections::BTreeSet;
use std::path::{Path, PathBuf};

use serde::{Deserialize, Serialize};

use crate::catalog::Catalog;
use crate::plan::{self, Finding, Plan};
use crate::scan::{self, Report};

/// The file Studio adds next to `DllMain`, and its header.
pub const PORT_CPP: &str = "cdal_port.cpp";
pub const PORT_HPP: &str = "cdal_port.hpp";
/// What the copy remembers, so the to-do list works after Studio restarts. The `cdal-port-` prefix keeps it
/// out of scans and Check.
pub const PLAN_JSON: &str = "cdal-port-plan.json";
/// Marks every block Studio adds, so running the setup twice changes nothing.
const MARK: &str = "added by CDAL Studio";

/// One thing Studio did, or one thing it couldn't do and the author has to.
#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct Step {
    pub title: String,
    /// true: Studio did it. false: the author does it, as `detail` says.
    pub done: bool,
    pub detail: String,
    /// The file it changed or the author should open, relative to the copy; empty when none.
    pub file: String,
    pub line: usize,
    /// Code for the author to paste, when the step is theirs.
    pub code: String,
}

impl Step {
    fn did(title: &str, file: &str, detail: impl Into<String>) -> Step {
        Step {
            title: title.into(),
            done: true,
            detail: detail.into(),
            file: file.into(),
            line: 0,
            code: String::new(),
        }
    }
    fn todo(title: &str, file: &str, detail: impl Into<String>, code: impl Into<String>) -> Step {
        Step {
            title: title.into(),
            done: false,
            detail: detail.into(),
            file: file.into(),
            line: 0,
            code: code.into(),
        }
    }
}

/// What the setup saved in the copy, for [`todos`].
#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct Saved {
    pub plan: Plan,
    /// The scan of the original folder (linked): the lines to move.
    pub before: Vec<Finding>,
    /// Where `cdal_port.cpp` went, relative to the copy.
    pub port_cpp: String,
    /// The setup steps, as [`apply`] returned them.
    pub steps: Vec<Step>,
}

fn rel(root: &Path, p: &Path) -> String {
    p.strip_prefix(root).unwrap_or(p).to_string_lossy().replace('\\', "/")
}

fn is_vendor(root: &Path, p: &Path) -> bool {
    p.strip_prefix(root)
        .unwrap_or(p)
        .parent()
        .map(|d| {
            d.components()
                .any(|c| scan::VENDOR_DIRS.contains(&c.as_os_str().to_string_lossy().to_lowercase().as_str()))
        })
        .unwrap_or(false)
}

// ---------------------------------------------------------------- cdal_port.cpp / .hpp

fn c_str(s: &str) -> String {
    s.replace('\\', "\\\\").replace('"', "\\\"")
}

pub fn port_hpp(mod_name: &str) -> String {
    format!(
        r#"#pragma once
// CDAL for {name} ({MARK}). Include this where the mod hooks the game. See {PORT_CPP}.
#ifndef CDAL_SHARED
#define CDAL_SHARED
#endif
#include <cdal/cdal.hpp>
#include <cdal/hooks.hpp>
#include <cdal/ids.hpp>
#include <cstdint>
#include <initializer_list>
#include <string>

namespace cdal_port {{
inline constexpr char kMod[] = "{mod}";
namespace ids = cdal::ids;

// true only in CrimsonDesert.exe: ASI loaders also load mods into crashpad_handler.exe.
bool in_game_process();
// cdal::init() the first time it's called (never from DllMain), then whether CDAL is usable. Logs why not.
bool ready();
// One per feature, before it touches the game: ready() and cdal::Feature's require(ids). When false it has logged
// "<feature> off on CDAL <build>: <missing IDs>"; switch that feature off and keep the others running.
bool require(const char* feature, std::initializer_list<std::uint32_t> ids);
// Hook options with this mod's name as the owner (shown in CDAL/hooks.log and in conflicts).
inline cdal::hooks::Options owner() {{ return {{kMod, 0}}; }}
// One line to "<this mod's file>.cdal.log" next to the mod, and to the debugger.
void log(const char* fmt, ...);
}}  // namespace cdal_port
"#,
        name = plan_name_comment(mod_name),
        mod = c_str(mod_name)
    )
}

fn plan_name_comment(s: &str) -> String {
    s.replace(['\n', '\r'], " ")
}

pub fn port_cpp() -> String {
    format!(
        r#"// CDAL start-up for this mod ({MARK}): the process check, cdal::init() once, require() with a log
// line, and the log file. docs/agents/PORTING.md steps 3 to 5.
#include "{PORT_HPP}"

#include <Windows.h>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace cdal_port {{
namespace {{
char g_marker;
std::once_flag g_once;
bool g_ready = false;
}}  // namespace

void log(const char* fmt, ...) {{
    char line[1024];
    va_list a;
    va_start(a, fmt);
    std::vsnprintf(line, sizeof line, fmt, a);
    va_end(a);
    OutputDebugStringA(line);
    OutputDebugStringA("\n");
    HMODULE self = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       &g_marker, &self);
    char path[MAX_PATH + 16];
    const DWORD n = GetModuleFileNameA(self, path, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return;
    std::memcpy(path + n, ".cdal.log", 10);
    FILE* f = nullptr;
    if (fopen_s(&f, path, "a") == 0 && f) {{
        std::fprintf(f, "[%s] %s\n", kMod, line);
        std::fclose(f);
    }}
}}

bool in_game_process() {{
    wchar_t path[MAX_PATH * 4];
    const DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH * 4);
    const wchar_t* name = path + n;
    while (name > path && name[-1] != L'\\' && name[-1] != L'/') --name;
    return CompareStringOrdinal(name, -1, L"CrimsonDesert.exe", -1, TRUE) == CSTR_EQUAL;
}}

bool ready() {{
    std::call_once(g_once, [] {{
        g_ready = cdal::init();
        if (g_ready) {{
            log("CDAL %s", cdal::build().c_str());
        }} else {{
            log("CDAL not available: %s", cdal::last_error().c_str());
        }}
    }});
    return g_ready;
}}

bool require(const char* feature, std::initializer_list<std::uint32_t> ids) {{
    if (!ready()) {{
        log("%s off: CDAL isn't available", feature);
        return false;
    }}
    std::string missing;
    cdal::Feature reported{{kMod, feature}};  // tells cdal.dll the feature's state, for hooks.log and crash notes
    if (!reported.require(ids, &missing)) {{
        log("%s off on CDAL %s: %s", feature, cdal::build().c_str(), missing.c_str());
        return false;
    }}
    return true;
}}
}}  // namespace cdal_port
"#
    )
}

// ---------------------------------------------------------------- DllMain

/// Adds the include and, as the first statement of `DllMain`, the process check. None when `DllMain`'s
/// definition or its reason parameter can't be found.
pub fn wire_dllmain(text: &str) -> Option<String> {
    if text.contains("cdal_port::in_game_process") {
        return Some(text.to_string());
    }
    let mut from = 0;
    while let Some(i) = text[from..].find("DllMain").map(|i| i + from) {
        from = i + 7;
        let rest = &text[from..];
        let open = rest.find(|c: char| !c.is_whitespace())?;
        if !rest[open..].starts_with('(') {
            continue;
        }
        let close = rest[open..].find(')')? + open;
        let params: Vec<&str> = rest[open + 1..close].split(',').collect();
        let after = &rest[close + 1..];
        let next = after.find(|c: char| !c.is_whitespace())?;
        if !after[next..].starts_with('{') {
            continue; // a declaration
        }
        let reason = params.get(1)?.trim();
        let reason = reason.rsplit(|c: char| !(c.is_alphanumeric() || c == '_')).next()?;
        if reason.is_empty() || matches!(reason, "DWORD" | "ULONG" | "UINT" | "unsigned" | "int") {
            return None; // unnamed
        }
        let brace = from + close + 1 + next + 1;
        let call = format!(
            "\n    // CDAL ({MARK}): ASI loaders also load mods into crashpad_handler.exe; do nothing there.\n    if ({reason} == DLL_PROCESS_ATTACH && !cdal_port::in_game_process()) return TRUE;"
        );
        let mut out = String::with_capacity(text.len() + 300);
        out.push_str(&text[..brace]);
        out.push_str(&call);
        out.push_str(&text[brace..]);
        return Some(add_include(&out));
    }
    None
}

fn add_include(text: &str) -> String {
    let line = format!("#include \"{PORT_HPP}\"  // {MARK}\n");
    // After the last #include near the top, else at the start.
    let mut at = 0;
    let mut pos = 0;
    for l in text.split_inclusive('\n') {
        if l.trim_start().starts_with("#include") {
            at = pos + l.len();
        }
        pos += l.len();
        if l.contains("DllMain") {
            break;
        }
    }
    let mut out = String::with_capacity(text.len() + line.len() + 1);
    out.push_str(&text[..at]);
    if at > 0 && !text[..at].ends_with('\n') {
        out.push('\n');
    }
    out.push_str(&line);
    out.push_str(&text[at..]);
    out
}

// ---------------------------------------------------------------- the build

/// The first `add_library(<name> SHARED|MODULE` target in a CMakeLists.txt.
pub fn cmake_target(text: &str) -> Option<String> {
    let re = regex::Regex::new(r"(?i)add_library\s*\(\s*([A-Za-z0-9_.+\-${}]+)\s+(SHARED|MODULE)\b").ok()?;
    re.captures(text).map(|c| c[1].to_string())
}

/// The CMake lines that add `cpp` (relative to the CMakeLists.txt) and CDAL to `target`.
pub fn wire_cmake(text: &str, target: &str, cpp: &str, sdk: &str) -> String {
    if text.contains(MARK) {
        return text.to_string();
    }
    let sdk = sdk.replace('\\', "/");
    let mut out = text.trim_end().to_string();
    out += &format!(
        "\n\n# ---- CDAL ({MARK}) ----\nset(CDAL_SDK \"{sdk}\" CACHE PATH \"The unzipped CDAL SDK folder\")\ntarget_sources({target} PRIVATE {cpp})\ntarget_include_directories({target} PRIVATE \"${{CDAL_SDK}}/include\")\ntarget_compile_definitions({target} PRIVATE CDAL_SHARED)\ntarget_link_libraries({target} PRIVATE \"${{CDAL_SDK}}/lib/cdal.lib\")\n"
    );
    out
}

/// Prepends `value;` to `<tag>` inside every `<group>` block (adding the tag when missing).
fn prepend_in(text: &str, group: &str, tag: &str, value: &str) -> String {
    let open = format!("<{group}>");
    let close = format!("</{group}>");
    let mut out = String::with_capacity(text.len() + 256);
    let mut rest = text;
    while let Some(i) = rest.find(&open) {
        let Some(j) = rest[i..].find(&close).map(|j| j + i) else {
            break;
        };
        out.push_str(&rest[..i + open.len()]);
        let block = &rest[i + open.len()..j];
        let t_open = format!("<{tag}>");
        if let Some(k) = block.find(&t_open) {
            let k = k + t_open.len();
            out.push_str(&block[..k]);
            if !block[k..].starts_with(value) {
                out.push_str(value);
                out.push(';');
            }
            out.push_str(&block[k..]);
        } else {
            let indent = block
                .lines()
                .find(|l| !l.trim().is_empty())
                .map(|l| l.len() - l.trim_start().len())
                .unwrap_or(6);
            out.push_str(block.trim_end_matches([' ', '\t']));
            if !block.contains('\n') {
                out.push('\n');
            }
            out.push_str(&format!("{}<{tag}>{value};%({tag})</{tag}>\n", " ".repeat(indent)));
            let close_indent = indent.saturating_sub(2);
            out.push_str(&" ".repeat(close_indent));
        }
        out.push_str(&close);
        rest = &rest[j + close.len()..];
    }
    out.push_str(rest);
    out
}

/// The Visual Studio project with CDAL added: CDAL_SHARED, the SDK's include and lib folders, cdal.lib and
/// `cpp` (relative to the project, backslashes). None when the project has no compile settings to extend.
pub fn wire_vcxproj(text: &str, cpp: &str, sdk: &str) -> Option<String> {
    if text.contains(PORT_CPP) {
        return Some(text.to_string());
    }
    let sdk = sdk.trim_end_matches(['\\', '/']).replace('/', "\\");
    let mut t = text.to_string();
    if !t.contains("<ClCompile>") || !t.contains("<Link>") {
        let targets = t.find("<Import Project=\"$(VCTargetsPath)\\Microsoft.Cpp.targets\"")?;
        let block =
            "  <ItemDefinitionGroup>\n    <ClCompile>\n    </ClCompile>\n    <Link>\n    </Link>\n  </ItemDefinitionGroup>\n";
        t.insert_str(targets, block);
    }
    t = prepend_in(&t, "ClCompile", "PreprocessorDefinitions", "CDAL_SHARED");
    t = prepend_in(&t, "ClCompile", "AdditionalIncludeDirectories", &format!("{sdk}\\include"));
    t = prepend_in(&t, "Link", "AdditionalDependencies", "cdal.lib");
    t = prepend_in(&t, "Link", "AdditionalLibraryDirectories", &format!("{sdk}\\lib"));
    let item = format!("<ClCompile Include=\"{cpp}\" />");
    if let Some(i) = t.find("<ClCompile Include=") {
        let line_start = t[..i].rfind('\n').map(|n| n + 1).unwrap_or(0);
        let indent = t[line_start..i].to_string();
        t.insert_str(line_start, &format!("{indent}{item}\n"));
    } else {
        let targets = t.find("<Import Project=\"$(VCTargetsPath)\\Microsoft.Cpp.targets\"")?;
        t.insert_str(targets, &format!("  <ItemGroup>\n    {item}\n  </ItemGroup>\n"));
    }
    Some(t)
}

// ---------------------------------------------------------------- the setup

fn read(p: &Path) -> Option<String> {
    std::fs::read_to_string(p).ok()
}

fn write(p: &Path, s: &str) -> Result<(), String> {
    std::fs::write(p, s).map_err(|e| format!("couldn't write {}: {e}", p.display()))
}

/// Does the setup in `copy` (a work copy of the scanned folder; `rep` is the scan of the original, whose
/// relative paths are the copy's too), saves what [`todos`] needs, and returns what it did and couldn't.
pub fn apply(rep: &Report, plan: &Plan, copy: &Path) -> Result<Vec<Step>, String> {
    let sdk = plan.sdk.trim();
    if sdk.is_empty() {
        return Err(
            "Choose the CDAL SDK folder first (Set up, or Settings): the build needs its include and lib folders.".into(),
        );
    }
    let mut steps = Vec::new();

    // 1. Where DllMain is: cdal_port.cpp goes next to it.
    let main_file = rep
        .dllmain
        .iter()
        .filter_map(|d| d.rsplit_once(':').map(|(f, _)| f.to_string()))
        .find(|f| copy.join(f).is_file());
    let port_dir: PathBuf = main_file
        .as_ref()
        .and_then(|f| copy.join(f).parent().map(Path::to_path_buf))
        .unwrap_or_else(|| copy.to_path_buf());
    let cpp_path = port_dir.join(PORT_CPP);
    write(&cpp_path, &port_cpp())?;
    write(&port_dir.join(PORT_HPP), &port_hpp(&plan.mod_name))?;
    let cpp_rel = rel(copy, &cpp_path);
    steps.push(Step::did(
        &tr("Added CDAL's start-up", &[]),
        &cpp_rel,
        format!("{PORT_CPP} and {PORT_HPP}: the process check, cdal::init() the first time a feature asks, cdal_port::require() that logs why a feature is off, and a log file next to the mod."),
    ));

    // 2. DllMain.
    let check_code = "if (reason == DLL_PROCESS_ATTACH && !cdal_port::in_game_process()) return TRUE;";
    match &main_file {
        Some(f) => {
            let p = copy.join(f);
            match read(&p).as_deref().and_then(wire_dllmain) {
                Some(t) => {
                    write(&p, &t)?;
                    steps.push(Step::did(
                        &tr("Added the process check to DllMain", &[]),
                        f,
                        tr("DllMain now returns at once outside CrimsonDesert.exe; inside the game the mod starts as before.", &[]),
                    ));
                }
                None => steps.push(Step::todo(
                    &tr("Add the process check to DllMain", &[]),
                    f,
                    tr("Studio couldn't find where DllMain's body starts. Make this its first line (with your name for the reason argument), and #include \"cdal_port.hpp\" at the top of the file.", &[]),
                    check_code,
                )),
            }
        }
        None => steps.push(Step::todo(
            &tr("Add the process check where the mod starts", &[]),
            "",
            tr("The scan found no DllMain. Where the mod starts, return at once unless this is true, with #include \"cdal_port.hpp\".", &[]),
            "cdal_port::in_game_process()",
        )),
    }

    // 3. The build: CMake and/or Visual Studio projects that build a DLL.
    let files = crate::text::walk_limit(
        copy,
        &|d: &str| d.starts_with('.') || scan::VENDOR_DIRS.contains(&d.to_lowercase().as_str()),
        20_000,
    )
    .0;
    let mut wired = false;
    let mut cmakes: Vec<&PathBuf> = files
        .iter()
        .filter(|p| p.file_name().is_some_and(|n| n.eq_ignore_ascii_case("CMakeLists.txt")) && !is_vendor(copy, p))
        .collect();
    cmakes.sort_by_key(|p| p.components().count());
    for p in cmakes {
        let Some(t) = read(p) else { continue };
        let Some(target) = cmake_target(&t) else { continue };
        let dir = p.parent().unwrap_or(copy);
        let cpp_from_here = cpp_path.strip_prefix(dir).map(|r| r.to_string_lossy().replace('\\', "/"));
        let cpp_from_here = cpp_from_here.unwrap_or_else(|_| cpp_path.to_string_lossy().replace('\\', "/"));
        write(p, &wire_cmake(&t, &target, &cpp_from_here, sdk))?;
        steps.push(Step::did(
            &tr("Added CDAL to the CMake build", &[]),
            &rel(copy, p),
            format!("Target {target}: {PORT_CPP}, CDAL_SHARED, the SDK's include folder and cdal.lib (CDAL_SDK = {sdk})."),
        ));
        wired = true;
        break;
    }
    for p in files
        .iter()
        .filter(|p| crate::text::ext_lower(p) == ".vcxproj" && !is_vendor(copy, p))
    {
        let Some(t) = read(p) else { continue };
        if !t.contains("DynamicLibrary") {
            continue;
        }
        let dir = p.parent().unwrap_or(copy);
        let cpp_from_here = cpp_path
            .strip_prefix(dir)
            .map(|r| r.to_string_lossy().replace('/', "\\"))
            .unwrap_or_else(|_| cpp_path.to_string_lossy().to_string());
        if let Some(n) = wire_vcxproj(&t, &cpp_from_here, sdk) {
            write(p, &n)?;
            steps.push(Step::did(
                &tr("Added CDAL to the Visual Studio project", &[]),
                &rel(copy, p),
                format!("Every configuration: {PORT_CPP}, CDAL_SHARED, {sdk}\\include and cdal.lib from {sdk}\\lib."),
            ));
            wired = true;
        }
    }
    if !wired {
        steps.push(Step::todo(
            &tr("Add CDAL to the build", &[]),
            "",
            tr("Studio found no CMakeLists.txt or Visual Studio project that builds a DLL. In the mod's build: compile {cpp_rel}, define CDAL_SHARED, add {sdk}/include to the include folders and link {sdk}/lib/cdal.lib.", &[("cpp_rel", (cpp_rel).to_string()), ("sdk", (sdk).to_string())]),
            String::new(),
        ));
    }
    Ok(steps)
}

/// The plan's files, for the work copy: plan, per-feature code, AI prompt, scan report, the plan's IDs and the
/// scan of each part whose source the author gave.
pub fn plan_files(cat: &Catalog, rep: &Report, plan: &Plan) -> Vec<(String, String)> {
    let r = plan::render(cat, rep, plan);
    let mut out = vec![
        ("cdal-port-plan.md".into(), r.markdown),
        ("cdal-port-features.cpp".into(), r.cpp),
        ("cdal-agent-prompt.txt".into(), r.agent_prompt),
        ("cdal-port-scan.md".into(), scan::to_markdown(rep, cat)),
        (plan::IDS_FILE.into(), plan::ids_markdown(cat, plan)),
    ];
    for p in plan.parts.iter().filter(|p| !p.source.trim().is_empty()) {
        let md = match scan::scan(cat, Path::new(p.source.trim()), false) {
            Ok(s) => scan::to_markdown(&s, cat),
            Err(e) => format!("# CDAL port scan\n\nStudio couldn't scan {}: {e}\n", p.source.trim()),
        };
        out.push((plan::part_scan_file(&p.name), md));
    }
    out
}

/// The source folders of the plan's parts, and where each goes in the work copy.
pub fn part_dirs(plan: &Plan) -> Vec<(String, PathBuf)> {
    plan.parts
        .iter()
        .filter(|p| !p.source.trim().is_empty())
        .map(|p| (plan::part_folder(&p.name), PathBuf::from(p.source.trim())))
        .collect()
}

/// "Let Studio do the setup": a work copy of `src` (scanned as `rep`) with the plan's files, the setup
/// applied and saved. The original folder is only read.
pub fn start(cat: &Catalog, rep: &Report, plan: &Plan, src: &Path) -> Result<(crate::workcopy::WorkCopy, Saved), String> {
    if plan.sdk.trim().is_empty() {
        return Err(
            "Choose the CDAL SDK folder first (Set up, or Settings): the build needs its include and lib folders.".into(),
        );
    }
    let wc = crate::workcopy::make_with(src, &plan_files(cat, rep, plan), &part_dirs(plan))?;
    let steps = match apply(rep, plan, &wc.folder) {
        Ok(s) => s,
        Err(e) => {
            let _ = std::fs::remove_dir_all(&wc.folder);
            return Err(e);
        }
    };
    let port_cpp = steps.first().filter(|s| s.done).map(|s| s.file.clone()).unwrap_or_default();
    let saved = Saved {
        plan: plan.clone(),
        before: plan::findings_linked(cat, rep, src),
        port_cpp,
        steps,
    };
    save(&wc.folder, &saved)?;
    Ok((wc, saved))
}

/// The to-do list of a copy [`start`] made, from a fresh scan of it.
pub fn todos_for(cat: &Catalog, copy: &Path) -> Result<(Saved, Vec<Todo>), String> {
    let saved = load(copy)?;
    let now = scan::scan(cat, copy, false).map_err(|e| e.to_string())?;
    let mut list = todos(cat, &saved, &now);
    // The clean-up ticks off once no hook call is left and Check finds no hook library in the build files.
    if now.hooks.is_empty() {
        if let Some(t) = list.iter_mut().find(|t| t.group == "cleanup") {
            t.done = crate::check::run(cat, copy)
                .map(|r| {
                    r.items
                        .iter()
                        .any(|i| i.id == "hooklibs" && i.state == crate::doctor::State::Ok)
                })
                .unwrap_or(false);
        }
    }
    Ok((saved, list))
}

/// Saves what [`todos`] needs into the copy.
pub fn save(copy: &Path, saved: &Saved) -> Result<(), String> {
    let j = serde_json::to_string_pretty(saved).map_err(|e| e.to_string())?;
    write(&copy.join(PLAN_JSON), &j)
}

pub fn load(copy: &Path) -> Result<Saved, String> {
    let t = read(&copy.join(PLAN_JSON))
        .ok_or_else(|| format!("{} isn't a folder Studio set up (no {PLAN_JSON} in it)", copy.display()))?;
    serde_json::from_str(&t).map_err(|e| format!("{PLAN_JSON} is damaged: {e}"))
}

// ---------------------------------------------------------------- the to-do list

/// One line of the to-do list.
#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct Todo {
    /// "setup" (a step Studio couldn't do), "hook" (a hook to move, with the pattern it uses), "address"
    /// (a pattern or address not tied to a hook), "gone" (code the game no longer has), "missing" (no CDAL
    /// ID yet) or "cleanup".
    pub group: String,
    pub feature: String,
    pub title: String,
    pub detail: String,
    pub file: String,
    /// Where it is now (0 when it's done or has no line).
    pub line: usize,
    /// The old code on that line.
    pub text: String,
    /// The other lines that go with it (the patterns a hook uses), as `file:line` now; empty when gone.
    #[serde(default)]
    pub also: Vec<String>,
    /// The CDAL IDs it uses.
    #[serde(default)]
    pub ids: Vec<String>,
    /// Code to paste.
    pub code: String,
    /// For a "gone" item: what the retired ID's description says about why it went and what to use instead.
    #[serde(default)]
    pub note: String,
    /// For a "gone" item: "replace" (CDAL names a current ID to use instead; `ids` lists the retired one,
    /// then the replacements) or "request" (none yet: send the filled-in ID request at `url`).
    #[serde(default)]
    pub fix: String,
    /// For a "gone" item: the "Request an ID" form, filled in.
    #[serde(default)]
    pub url: String,
    pub done: bool,
    /// The function it's in and the kind of call, for merging calls that go together.
    #[serde(default, skip_serializing)]
    via: String,
    #[serde(default, skip_serializing)]
    what: String,
}

/// The current IDs a retired ID's description names as what to use instead, in the order it names them:
/// `(id 146)`, `(146) and (168)`, `(201, 202)`, `id 80` or a full name such as `Appearance::ApplyEquipmentBatch`.
pub fn replacements(cat: &Catalog, id: &str) -> Vec<String> {
    use regex::Regex;
    use std::sync::OnceLock;
    static RE: OnceLock<(Regex, Regex, Regex)> = OnceLock::new();
    let (paren, idn, name) = RE.get_or_init(|| {
        (
            Regex::new(r"\(\s*(?:ids?\s+)?(\d+(?:\s*(?:,|and)\s*(?:id\s+)?\d+)*)\s*\)").unwrap(),
            Regex::new(r"\bids?\s+(\d+)\b").unwrap(),
            Regex::new(r"\b([A-Z][A-Za-z0-9_]*::[A-Za-z0-9_]+)\b").unwrap(),
        )
    });
    let Some(me) = cat.by_name(id) else { return vec![] };
    let d = &me.description;
    // Only what the retirement part says: the text before it describes the old site, not a replacement.
    let from = ["Retired", "No value on"].iter().filter_map(|k| d.find(k)).min().unwrap_or(0);
    let d = &d[from..];
    let mut hits: Vec<(usize, u32)> = Vec::new();
    for c in paren.captures_iter(d) {
        let at = c.get(0).unwrap().start();
        for n in c[1].split(|ch: char| !ch.is_ascii_digit()).filter_map(|x| x.parse().ok()) {
            hits.push((at, n));
        }
    }
    for c in idn.captures_iter(d) {
        if let Ok(n) = c[1].parse() {
            hits.push((c.get(0).unwrap().start(), n));
        }
    }
    for c in name.captures_iter(d) {
        if let Some(x) = cat.by_name(&c[1]) {
            hits.push((c.get(0).unwrap().start(), x.id));
        }
    }
    hits.sort();
    let mut out: Vec<String> = Vec::new();
    for (_, n) in hits {
        if let Some(x) = cat.get(n) {
            if !x.retired && x.id != me.id && !out.contains(&x.name) {
                out.push(x.name.clone());
            }
        }
    }
    out
}

fn enc(s: &str) -> String {
    let mut o = String::new();
    for b in s.bytes() {
        match b {
            b'A'..=b'Z' | b'a'..=b'z' | b'0'..=b'9' | b'-' | b'_' | b'.' | b'~' => o.push(b as char),
            _ => o.push_str(&format!("%{b:02X}")),
        }
    }
    o
}

/// The "Request an ID" form on GitHub, filled in for a place a retired ID covered.
pub fn request_url(cat: &Catalog, retired: &str, mod_name: &str, feature: &str, old: &[&str]) -> String {
    let desc = cat.by_name(retired).map(|s| s.description.as_str()).unwrap_or("");
    let was = desc.split(" Retired").next().unwrap_or(desc).trim();
    let what = format!(
        "A current place for what retired ID {retired} covered: the game no longer has that code (CDAL's note on it says so).\n\nWhat it was: {was}\n\nWhat my mod does there ({feature}): <say in a few words>"
    );
    let title = format!("ID request: replacement for retired {retired}");
    let pattern = old.join("\n");
    format!(
        "https://github.com/cdal-dev/CDAL/issues/new?template=request-id.yml&labels=id+request&title={}&what={}&pattern={}&mod={}",
        enc(&title),
        enc(&what),
        enc(&pattern),
        enc(mod_name)
    )
}

/// The "Request an ID" form on GitHub, filled in for an ID that has no value on a game build.
pub fn value_request_url(cat: &Catalog, id: &str, build: &str, mod_name: &str, feature: &str) -> String {
    let desc = cat.by_name(id).map(|s| s.description.as_str()).unwrap_or("");
    let what = format!(
        "CDAL has no value for {id} on game build {build}.\n\nWhat it is: {}\n\nWhat my mod uses it for{}: <say in a few words>",
        crate::text::take_chars(desc, 400),
        if feature.is_empty() { String::new() } else { format!(" ({feature})") }
    );
    let title = format!("ID request: {id} on {build}");
    format!(
        "https://github.com/cdal-dev/CDAL/issues/new?template=request-id.yml&labels=id+request&title={}&what={}&mod={}",
        enc(&title),
        enc(&what),
        enc(mod_name)
    )
}

/// Fills in a "gone" item: CDAL's note, then either the code for the ID the note names instead, or the steps
/// to have the place mapped again, with the ID request filled in.
#[allow(clippy::too_many_arguments)]
fn gone_fix(cat: &Catalog, t: &mut Todo, r: &str, hook: Option<&str>, line: &str, old: &[&str], mod_name: &str, feature: &str) {
    t.group = "gone".into();
    t.note = retired_note(cat, r);
    let instead = replacements(cat, r);
    t.ids = std::iter::once(r.to_string()).chain(instead.iter().cloned()).collect();
    if !instead.is_empty() {
        let kind = |n: &str| cat.by_name(n).map(|x| x.kind.clone()).unwrap_or_default();
        let hookable = |n: &&String| matches!(kind(n).as_str(), "code" | "function");
        // A hook moves to the first replacement it can hook; data and offsets are read instead.
        let new = match hook {
            Some(_) => instead.iter().find(hookable).unwrap_or(&instead[0]).clone(),
            None => instead[0].clone(),
        };
        let others: Vec<&str> = instead.iter().filter(|n| **n != new).map(String::as_str).collect();
        let more = if others.is_empty() {
            String::new()
        } else {
            format!(" It also names {} for the rest of the job.", others.join(", "))
        };
        t.fix = "replace".into();
        let short_new = short(cat, &new);
        let feat = c_str(feature);
        match hook {
            Some(w) if hookable(&&new) => {
                t.detail = tr("The game no longer has the code {r} pointed at, so this part doesn't work on current builds, ported or not. CDAL's note names {new} as the place to hook now.{more} Read {new} in the ID list: it is a different place, so its registers and arguments differ from the old site. Rewrite the callback for them, replace the old hook call with the code below and delete the old pattern.", &[("r", (r).to_string()), ("new", (new).to_string()), ("more", (more).to_string())]);
                // A function hook can't go on an instruction inside a function: that's a mid hook.
                let w = if kind(&new) == "code" && !w.to_lowercase().contains("mid") {
                    "mid hook"
                } else {
                    w
                };
                t.code = format!(
                    "// Replaces retired {r}. The registers and arguments are {new}'s now: read its description.\n{}",
                    hook_code(w, line, &short_new, feature)
                );
            }
            _ => {
                // Nothing to hook: the note says to read these (globals, struct offsets) where the mod needs them.
                let reads: Vec<String> = instead
                    .iter()
                    .filter(|n| matches!(kind(n).as_str(), "data" | "offset"))
                    .cloned()
                    .collect();
                let list = if reads.is_empty() || hook.is_none() {
                    vec![new.clone()]
                } else {
                    reads
                };
                let rest: Vec<&str> = instead.iter().filter(|n| !list.contains(n)).map(String::as_str).collect();
                let more = if rest.is_empty() {
                    String::new()
                } else {
                    format!(" It also names {} for the rest of the job.", rest.join(", "))
                };
                t.detail = if hook.is_none() {
                    format!("The game no longer has the code {r} pointed at, so this pattern finds nothing on current builds. CDAL's note names {new} instead: use its address where the mod used this pattern's, after reading {new} in the ID list (it is a different place, so what the code there does differs). Delete the old pattern.{more}")
                } else {
                    format!(
                    "The game no longer has the code {r} pointed at, so this part doesn't work on current builds, ported or not. CDAL's note says to read {} instead, so no hook is needed: delete the old hook call and pattern, and read these where the mod used what the hook captured. Read each one in the ID list for how many times to dereference.{more}",
                    list.join(" and ")
                )
                };
                let ids: Vec<String> = list.iter().map(|n| format!("cdal::ids::{}", short(cat, n))).collect();
                let mut c = format!(
                    "// Replaces retired {r}: read these where the mod needs them (see CDAL's note).\nif (!cdal_port::require(\"{feat}\", {{{}}})) return false;\n",
                    ids.join(", ")
                );
                for (n, id) in list.iter().zip(&ids) {
                    let v = short(cat, n).replace("::", "_");
                    if kind(n) == "offset" {
                        c.push_str(&format!(
                            "const auto {v} = *cdal::value({id});  // a struct offset (require() checked it)\n"
                        ));
                    } else {
                        c.push_str(&format!(
                            "const auto {v} = cdal::address({id});  // dereference as its description says\n"
                        ));
                    }
                }
                t.code = c.trim_end().to_string();
            }
        }
    } else {
        t.detail = tr("The game no longer has the code {r} pointed at, and no current CDAL ID covers it yet, so it has to be found again in the current game. 1. Send the ID request Studio filled in (Request a new place): it says what the old code did and holds the mod's old pattern. 2. CDAL's maintainers look for the place with the same effect on the current build (often the function around the old code, or a step outside the game's protected code) and add an ID. 3. When the next CDAL data has it, Check shows this item with that ID and the code to paste. Until then, keep this feature switched off with require() so the rest of the mod runs.", &[("r", (r).to_string())]);
        t.fix = "request".into();
        t.code = String::new();
    }
    t.url = request_url(cat, r, mod_name, feature, old);
}

/// What a retired ID's description says about why it went and what to use instead: the text from its
/// "Retired" (or "No value on") sentence on, up to about 1000 characters, ending on a sentence.
pub fn retired_note(cat: &Catalog, id: &str) -> String {
    let Some(d) = cat.by_name(id).map(|s| s.description.as_str()) else {
        return String::new();
    };
    let at = ["Retired", "No value on", "1.0x only"]
        .iter()
        .filter_map(|k| d.find(k))
        .min()
        .unwrap_or(0);
    let rest = &d[at..];
    if rest.chars().count() <= 1000 {
        return rest.trim().to_string();
    }
    let cut: String = rest.chars().take(1000).collect();
    match cut.rfind(". ") {
        Some(i) => cut[..=i].trim().to_string(),
        None => format!("{}…", cut.trim_end()),
    }
}

fn short(cat: &Catalog, id: &str) -> String {
    cat.by_name(id)
        .map(|s| s.short_cpp().to_string())
        .unwrap_or_else(|| id.to_string())
}

fn same(a: &Finding, b: &Finding) -> bool {
    a.kind == b.kind && a.file == b.file && a.text == b.text
}

/// Where the hook call's own `(` is on a line: the one after `MH_CreateHook`, `create_mid` and the like when the
/// line has one (`if (MH_CreateHook(a, b, c) != MH_OK)`), else the line's first `(`.
fn call_open(text: &str) -> Option<usize> {
    static CALL: std::sync::OnceLock<regex::Regex> = std::sync::OnceLock::new();
    let call = CALL.get_or_init(|| {
        regex::Regex::new(
            r"\b(?:MH_CreateHook(?:Api)?(?:Ex)?|safetyhook::create_(?:inline|mid)|SafetyHook(?:Inline|Mid)::create|DetourAttach|WriteProcessMemory|VirtualProtect)\s*\(",
        )
        .unwrap()
    });
    call.find(text).map(|m| m.end() - 1).or_else(|| text.find('('))
}

/// The arguments of the hook call on a line, or of its first call: `create(a, f(b, c), d)` gives
/// `["a", "f(b, c)", "d"]`.
fn call_args(text: &str) -> Vec<String> {
    let Some(open) = call_open(text) else { return vec![] };
    let mut depth = 0;
    let mut cur = String::new();
    let mut out = Vec::new();
    for c in text[open + 1..].chars() {
        match c {
            '(' | '<' | '[' | '{' => {
                depth += 1;
                cur.push(c)
            }
            ')' | '>' | ']' | '}' if depth > 0 => {
                depth -= 1;
                cur.push(c)
            }
            ')' => break,
            ',' if depth == 0 => out.push(std::mem::take(&mut cur).trim().to_string()),
            _ => cur.push(c),
        }
    }
    if !cur.trim().is_empty() {
        out.push(cur.trim().to_string());
    }
    out
}

/// The C++ name in an argument such as `&MyDetour`, `(void*)&MyDetour` or `reinterpret_cast<void**>(&oApply)`:
/// the last identifier, so a cast in front of it isn't taken for part of the name. Empty for a lambda, a null
/// pointer or a number.
fn bare(expr: &str) -> String {
    static ID: std::sync::OnceLock<regex::Regex> = std::sync::OnceLock::new();
    let id = ID.get_or_init(|| regex::Regex::new(r"[A-Za-z_]\w*(?:::[A-Za-z_]\w*)*").unwrap());
    let e = expr.trim();
    if e.starts_with('[') {
        return String::new();
    }
    match id.find_iter(e).last().map(|m| m.as_str()) {
        Some("nullptr" | "NULL" | "nullptr_t") | None => String::new(),
        Some(name) => name.to_string(),
    }
}

/// The CDAL code for one hook call, in place of the old one.
pub fn hook_code(what: &str, text: &str, id: &str, feature: &str) -> String {
    let args = call_args(text);
    let feat = c_str(feature);
    let req = format!("if (!cdal_port::require(\"{feat}\", {{cdal::ids::{id}}})) return false;  // or however this function says \"off\"\nstd::string err;\n");
    let w = what.to_lowercase();
    if w.contains("mid hook") {
        let cb = args
            .last()
            .map(|a| bare(a))
            .filter(|a| !a.is_empty())
            .unwrap_or_else(|| "OnHit".into());
        format!(
            "// {cb} takes cdal_context& instead of SafetyHookContext& (the same registers: ctx.rax, ctx.rcx ...).\n// The hook lasts as long as this object: static here, or the mod's global for the old hook as a cdal::hooks::MidHook.\n{req}static cdal::hooks::MidHook hook;\nhook = cdal::hooks::MidHook::create(cdal::ids::{id}, {cb}, cdal_port::owner(), &err);\nif (!hook) {{\n    cdal_port::log(\"{feat} off: %s\", err.c_str());  // names the other mod on a conflict\n    return false;\n}}"
        )
    } else if w.contains("minhook") || w.contains("inline") || w.contains("detours") || w.contains("function hook") {
        let det = args
            .get(1)
            .map(|a| bare(a))
            .filter(|a| !a.is_empty())
            .unwrap_or_else(|| "MyDetour".into());
        // DetourAttach(&original, detour) keeps the original in its first argument; MinHook in its third.
        let orig = args
            .get(if w.contains("detours") { 0 } else { 2 })
            .map(|a| bare(a))
            .filter(|a| !a.is_empty());
        // The hook object's name: the detour's own name without its namespace.
        let var = det.rsplit("::").next().unwrap_or(&det).to_string();
        let keep = match orig {
            Some(o) => format!("{o} = g_{var}.original();  // the rest of the chain, as before\n"),
            None => format!("// Where the detour called the old hook's original, call g_{var}.original()(...).\n"),
        };
        format!(
            "// At file level: static cdal::hooks::FunctionHook<decltype(&{det})> g_{var};\n{req}if (!g_{var}.install(cdal::ids::{id}, &{det}, cdal_port::owner(), &err)) {{\n    cdal_port::log(\"{feat} off: %s\", err.c_str());  // names the other mod on a conflict\n    return false;\n}}\n{keep}"
        )
    } else if w.contains("virtualprotect") || w.contains("patch") || w.contains("memcpy") {
        format!(
            "// A byte patch: check the bytes first (PORTING.md recipe 3). offset is from the ID's address.\n{req}static cdal::hooks::Patch patch;  // the patch lasts as long as this object\npatch = cdal::hooks::Patch::create(cdal::ids::{id}, /*offset*/ 0, {{/* new bytes */}}, cdal_port::owner(), &err);\nif (!patch) {{\n    cdal_port::log(\"{feat} off: %s\", err.c_str());\n    return false;\n}}"
        )
    } else {
        format!("{req}const auto address = cdal::address(cdal::ids::{id});")
    }
}

/// The to-do list for a copy Studio set up: `now` is a fresh scan of the copy.
pub fn todos(cat: &Catalog, saved: &Saved, now: &Report) -> Vec<Todo> {
    let now_f = plan::findings(cat, now);
    let before = &saved.before;
    let here = |b: &Finding| now_f.iter().find(|n| same(n, b)).map(|n| n.line);
    let at = |b: &Finding| here(b).map(|l| format!("{}:{l}", b.file));
    let by_key = |k: &str| before.iter().find(|x| x.key == k);
    let mut out = Vec::new();
    for s in saved.steps.iter().filter(|s| !s.done) {
        out.push(Todo {
            group: "setup".into(),
            feature: String::new(),
            title: s.title.clone(),
            detail: s.detail.clone(),
            file: s.file.clone(),
            line: s.line,
            text: String::new(),
            also: vec![],
            ids: vec![],
            code: s.code.clone(),
            note: String::new(),
            fix: String::new(),
            url: String::new(),
            done: s.title.contains("process check") && now.game_check,
            via: String::new(),
            what: String::new(),
        });
    }
    let used: BTreeSet<&str> = before.iter().flat_map(|h| h.uses.iter().map(String::as_str)).collect();
    let mut seen = BTreeSet::new();
    for f in &saved.plan.features {
        for k in &f.findings {
            let Some(b) = by_key(k) else { continue };
            if !seen.insert(b.key.clone()) || (b.kind != "hook" && used.contains(b.key.as_str())) {
                continue;
            }
            let line = here(b).unwrap_or(0);
            let mut t = Todo {
                via: b.via.clone(),
                what: if b.kind == "hook" {
                    b.action.split(':').next().unwrap_or("hook").trim().to_string()
                } else {
                    String::new()
                },
                group: String::new(),
                feature: f.name.clone(),
                title: String::new(),
                detail: String::new(),
                file: b.file.clone(),
                line,
                text: b.text.clone(),
                also: vec![],
                ids: vec![],
                code: String::new(),
                note: String::new(),
                fix: String::new(),
                url: String::new(),
                done: line == 0,
            };
            if b.kind == "hook" {
                let what = b.action.split(':').next().unwrap_or("hook").trim().to_string();
                // A second call of the same kind in the same function (VirtualProtect there and back): one item.
                if !b.via.is_empty() {
                    if let Some(prev) = out
                        .iter_mut()
                        .rev()
                        .find(|p: &&mut Todo| p.feature == f.name && p.file == b.file && p.via == b.via && p.what == what)
                    {
                        if let Some(a) = at(b) {
                            prev.also.push(a);
                        }
                        prev.done = prev.done && line == 0;
                        continue;
                    }
                }
                // A set-up call (MH_Initialize) hooks nothing: it goes once the hooks are on CDAL.
                if what.to_lowercase().contains("set-up") {
                    t.group = "hook".into();
                    t.title = if b.via.is_empty() {
                        format!("Take the {what} call out")
                    } else {
                        format!("Take the {what} call out of {}()", b.via)
                    };
                    t.detail =
                        "CDAL needs no set-up call of its own. Delete this line once every hook above goes through CDAL.".into();
                    out.push(t);
                    continue;
                }
                let srcs: Vec<&Finding> = b.uses.iter().filter_map(|k| by_key(k)).collect();
                let mut live: Vec<String> = Vec::new();
                for s in &srcs {
                    if let Some(i) = &s.id {
                        if !live.contains(i) {
                            live.push(i.clone());
                        }
                    }
                }
                let retired: Vec<String> = srcs.iter().flat_map(|s| s.retired.iter().cloned()).collect();
                t.also = srcs.iter().filter_map(|s| at(s)).collect();
                t.done = line == 0 && t.also.is_empty();
                let src_fn = srcs.first().map(|s| s.via.clone()).unwrap_or_default();
                let in_fn = if b.via.is_empty() {
                    String::new()
                } else {
                    tr(" in {name}()", &[("name", b.via.clone())])
                };
                if let Some(id) = live.first() {
                    t.group = "hook".into();
                    t.title = tr("Move the {what}{in_fn} to {id}", &[("what", (what).to_string()), ("in_fn", (in_fn).to_string()), ("id", (id).to_string())]);
                    t.ids = live.clone();
                    t.detail = tr("Replace the {what} call with the code below, then delete {pattern_fn} (its pattern). Read {id} in the ID list first: where it points and which registers hold what. If the old code added an offset to the pattern, it may differ.", &[("what", (what).to_string()), ("pattern_fn", (if src_fn.is_empty() { tr("the pattern scan", &[]) } else { format!("{src_fn}()") }).to_string()), ("id", (id).to_string())]);
                    t.code = hook_code(&what, &b.text, &short(cat, id), &f.name);
                } else if let Some(r) = retired.first() {
                    t.title = tr("The {what}{in_fn} hooks code the game no longer has", &[("what", (what).to_string()), ("in_fn", (in_fn).to_string())]);
                    let olds: Vec<&str> = srcs.iter().map(|s| s.text.as_str()).collect();
                    gone_fix(cat, &mut t, r, Some(&what), &b.text, &olds, &saved.plan.mod_name, &f.name);
                } else if !srcs.is_empty() {
                    t.group = "missing".into();
                    t.title = tr("The {what}{in_fn} has no CDAL ID yet", &[("what", (what).to_string()), ("in_fn", (in_fn).to_string())]);
                    t.detail = tr("Request an ID if other mods could hook the same place (docs/guides/REQUEST_IDS.md), else put the address in the mod's site pack (docs/guides/PACKS.md). Keep the old code until then.", &[]);
                } else {
                    t.group = "hook".into();
                    t.title = tr("Move the {what}{in_fn} to CDAL", &[("what", (what).to_string()), ("in_fn", (in_fn).to_string())]);
                    t.detail = tr("Studio couldn't tell which address this hook uses. Find where its target comes from, pick the CDAL ID for it, then: {action}", &[("action", (b.action.split_once(':').map(|x| x.1.trim()).unwrap_or(&b.action)).to_string())]);
                    t.code = hook_code(&what, &b.text, "YourId", &f.name);
                }
            } else {
                match (b.kind.as_str(), &b.id, b.retired.first()) {
                    ("pattern", None, Some(r)) => {
                        t.title = tr("A pattern for code the game no longer has", &[]);
                        let r = r.clone();
                        let old = b.text.clone();
                        gone_fix(cat, &mut t, &r, None, &old, &[old.as_str()], &saved.plan.mod_name, &f.name);
                    }
                    ("pattern", None, None) => {
                        t.group = "missing".into();
                        t.title = tr("A pattern with no CDAL ID yet", &[]);
                        t.detail = tr("Request an ID if other mods could use this address (docs/guides/REQUEST_IDS.md), else put it in the mod's site pack (docs/guides/PACKS.md). Keep the line until then.", &[]);
                    }
                    (_, Some(id), _) => {
                        t.group = "address".into();
                        t.title = tr("Use {id} here", &[("id", (id).to_string())]);
                        t.ids = vec![id.clone()];
                        t.detail = tr("Replace the {old} with the ID's address (after a require() for its feature). Read {id} in the ID list for how many times to dereference.", &[("old", if b.kind == "value" { tr("hardcoded address", &[]) } else { tr("pattern scan", &[]) }), ("id", (id).to_string())]);
                        t.code = format!(
                            "if (!cdal_port::require(\"{}\", {{cdal::ids::{s}}})) return false;\nconst auto address = cdal::address(cdal::ids::{s});",
                            c_str(&f.name),
                            s = short(cat, id)
                        );
                    }
                    _ => continue,
                }
            }
            out.push(t);
        }
    }
    if before.iter().any(|b| b.kind == "hook") {
        let left = now.hooks.len();
        out.push(Todo {
            group: "cleanup".into(),
            feature: String::new(),
            title: tr("Take the old hook library out of the build", &[]),
            detail: if left == 0 {
                "No MinHook, SafetyHook or Detours calls are left: remove the library from the build files and its #includes.".into()
            } else {
                format!("When the {left} hook call(s) still in the code are moved, remove MinHook, SafetyHook or Detours from the build.")
            },
            file: String::new(),
            line: 0,
            text: String::new(),
            also: vec![],
            ids: vec![],
            code: String::new(),
            note: String::new(),
            fix: String::new(),
            url: String::new(),
            done: false,
            via: String::new(),
            what: String::new(),
        });
    }
    // Most useful first: what Studio couldn't set up, hooks with their ID, other addresses, hooks Studio
    // couldn't place, then what waits on CDAL or is gone, and the clean-up last.
    let rank = |t: &Todo| match (t.group.as_str(), t.ids.is_empty()) {
        ("setup", _) => 0,
        ("hook", false) => 1,
        ("address", _) => 2,
        ("hook", true) => 3,
        ("missing", _) => 4,
        ("gone", _) => 5,
        _ => 6,
    };
    out.sort_by_key(|t| rank(t));
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn dllmain_gets_the_process_check() {
        let src = "#include <Windows.h>\n#include \"hooks.h\"\n\nBOOL APIENTRY DllMain(HMODULE h, DWORD ul_reason, LPVOID) {\n    if (ul_reason == DLL_PROCESS_ATTACH) CreateThread(0,0,Init,0,0,0);\n    return TRUE;\n}\n";
        let out = wire_dllmain(src).unwrap();
        assert!(out.contains("#include \"hooks.h\"\n#include \"cdal_port.hpp\""));
        let body = out.split("DllMain(").nth(1).unwrap();
        let first = body.find("cdal_port::in_game_process").unwrap();
        assert!(
            first < body.find("CreateThread").unwrap(),
            "the check runs before the mod's own start-up"
        );
        assert!(out.contains("if (ul_reason == DLL_PROCESS_ATTACH && !cdal_port::in_game_process()) return TRUE;"));
        assert_eq!(wire_dllmain(&out).unwrap(), out, "running it twice changes nothing");
        assert!(
            wire_dllmain("BOOL WINAPI DllMain(HINSTANCE, DWORD, LPVOID) { return TRUE; }").is_none(),
            "unnamed reason"
        );
        assert!(
            wire_dllmain("BOOL WINAPI DllMain(HINSTANCE h, DWORD r, LPVOID p);").is_none(),
            "declaration only"
        );
    }

    #[test]
    fn every_retired_id_gets_its_named_replacements() {
        let cat = Catalog::embedded().unwrap();
        let mut report = String::new();
        for r in cat.ids.iter().filter(|i| i.retired) {
            let list = replacements(&cat, &r.name);
            assert!(!list.contains(&r.name));
            assert!(list.iter().all(|n| !cat.by_name(n).unwrap().retired));
            report.push_str(&format!("{} {} -> {:?}\n", r.id, r.name, list));
        }
        println!("{report}");
        // ID 13's note names the function to hook (79) and the store that survives inside it (1344).
        assert_eq!(
            replacements(&cat, "StatEntry::SetCurrent_Write"),
            vec![
                "StatEntry::SetCurrent".to_string(),
                "StatEntry::SetCurrent_CurrentStore".to_string()
            ]
        );
    }

    #[test]
    fn hook_code_fits_the_old_call() {
        let mid = hook_code(
            "SafetyHook mid hook",
            "auto r = SafetyHookMid::create(reinterpret_cast<void*>(target), StatsCallback);",
            "StatusComponent::GetStatEntry_Hook",
            "Player hooks",
        );
        assert!(mid.contains("cdal::hooks::MidHook::create(cdal::ids::StatusComponent::GetStatEntry_Hook, StatsCallback, cdal_port::owner(), &err)"));
        assert!(mid.contains("cdal_port::require(\"Player hooks\", {cdal::ids::StatusComponent::GetStatEntry_Hook})"));
        let mh = hook_code(
            "MinHook function hook",
            "MH_CreateHook((LPVOID)addr, &hkApply, reinterpret_cast<LPVOID*>(&oApply));",
            "X::Y",
            "F",
        );
        assert!(mh.contains("FunctionHook<decltype(&hkApply)> g_hkApply"));
        assert!(mh.contains("g_hkApply.install(cdal::ids::X::Y, &hkApply, cdal_port::owner(), &err)"));
        assert!(mh.contains("oApply = g_hkApply.original();"));
        // The call inside an if, with C-style casts: the hook call's own arguments, and names without the cast.
        let mh = hook_code(
            "MinHook function hook",
            "if (MH_CreateHook((void*)addr, (void*)&hkApply, (void**)&oApply) != MH_OK) return false;",
            "X::Y",
            "F",
        );
        assert!(
            mh.contains("g_hkApply.install(cdal::ids::X::Y, &hkApply, cdal_port::owner(), &err)"),
            "{mh}"
        );
        assert!(mh.contains("oApply = g_hkApply.original();"), "{mh}");
        let mh = hook_code(
            "MinHook function hook",
            "MH_CreateHook(target, &ns::Detour, nullptr);",
            "X::Y",
            "F",
        );
        assert!(
            !mh.contains("g_ns::") && mh.contains("g_Detour.install(cdal::ids::X::Y, &ns::Detour,"),
            "{mh}"
        );
        assert!(mh.contains("call g_"), "no original kept: {mh}");
        let dt = hook_code(
            "Microsoft Detours hook",
            "DetourAttach(&(PVOID&)oApply, hkApply);",
            "X::Y",
            "F",
        );
        assert!(
            dt.contains("&hkApply, cdal_port::owner()") && dt.contains("oApply = g_hkApply.original();"),
            "{dt}"
        );
        assert_eq!(bare("[](SafetyHookContext& ctx) {"), "");
        assert_eq!(call_args("f(a, g(b, c), h<int, 2>(d))"), vec!["a", "g(b, c)", "h<int, 2>(d)"]);
    }

    #[test]
    fn cmake_and_vcxproj_get_cdal() {
        let c = "project(x)\nadd_library(my-mod SHARED src/a.cpp)\n";
        assert_eq!(cmake_target(c).as_deref(), Some("my-mod"));
        let out = wire_cmake(c, "my-mod", "src/cdal_port.cpp", "C:\\sdk");
        assert!(out.contains("target_sources(my-mod PRIVATE src/cdal_port.cpp)"));
        assert!(out.contains("set(CDAL_SDK \"C:/sdk\""));
        assert!(out.contains("target_compile_definitions(my-mod PRIVATE CDAL_SHARED)"));
        assert_eq!(wire_cmake(&out, "my-mod", "x", "y"), out);

        let v = "<Project>\n  <ItemDefinitionGroup Condition=\"r\">\n    <ClCompile>\n      <PreprocessorDefinitions>NDEBUG;%(PreprocessorDefinitions)</PreprocessorDefinitions>\n    </ClCompile>\n    <Link>\n      <SubSystem>Windows</SubSystem>\n    </Link>\n  </ItemDefinitionGroup>\n  <ItemGroup>\n    <ClCompile Include=\"dllmain.cpp\" />\n  </ItemGroup>\n  <Import Project=\"$(VCTargetsPath)\\Microsoft.Cpp.targets\" />\n</Project>\n";
        let out = wire_vcxproj(v, "cdal_port.cpp", "C:/sdk/").unwrap();
        assert!(out.contains("<PreprocessorDefinitions>CDAL_SHARED;NDEBUG;"));
        assert!(out.contains(
            "<AdditionalIncludeDirectories>C:\\sdk\\include;%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories>"
        ));
        assert!(out.contains("<AdditionalDependencies>cdal.lib;%(AdditionalDependencies)</AdditionalDependencies>"));
        assert!(out.contains("<AdditionalLibraryDirectories>C:\\sdk\\lib;"));
        assert!(out.contains("    <ClCompile Include=\"cdal_port.cpp\" />\n    <ClCompile Include=\"dllmain.cpp\" />"));
        assert_eq!(wire_vcxproj(&out, "cdal_port.cpp", "C:/sdk").unwrap(), out);
    }
}
