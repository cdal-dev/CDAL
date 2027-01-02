//! Scripter workbench helpers: browse installed BSX scripts, safely list/read/write
//! project files inside a root directory, and deploy + approve scripts to `bin64/BSX`.

use std::collections::{BTreeMap, BTreeSet};
use std::fs;
use std::io::{Read, Write};
use std::path::{Component, Path, PathBuf};
use std::process::{Command, Stdio};
use std::time::{Duration, Instant};

use flate2::read::DeflateDecoder;
use flate2::write::DeflateEncoder;
use flate2::{Compression, Crc};
use serde::{Deserialize, Serialize};
use serde_json::Value;
use sha2::{Digest, Sha256};

use crate::bsx_config::{self, read_ini_value, remove_ini_key, upsert_ini};
use crate::catalog::Catalog;
use crate::doctor::{self, State};
use crate::enroll::slug;
use crate::i18n::tr;
use crate::{check, scaffold, version_rules, Error, Result};

const SKIP_DIRS: &[&str] = &[".git", "target", "node_modules", "build", "__pycache__"];
const MAX_EDIT_BYTES: u64 = 2 * 1024 * 1024;
const MAX_HASH_TOTAL: usize = 8 * 1024 * 1024;

#[derive(Debug, Clone, Serialize)]
pub struct InstalledScript {
    pub id: String,
    pub folder: String,
    pub name: String,
    pub version: String,
    pub lua_api: u32,
    pub enabled: bool,
    pub changes: bool,
    pub native: bool,
    pub approved_changes: bool,
    pub approved_native: bool,
    pub needs_approval: bool,
    pub missing_caps: Vec<String>,
    /// What script.json says about other installed scripts and isn't met.
    pub notes: Vec<String>,
    pub current_sha256: Option<String>,
}

#[derive(Debug, Clone, Serialize)]
pub struct ConsentOutcome {
    pub script: InstalledScript,
    pub enabled_caps: Vec<String>,
    pub restart_required: bool,
}

#[derive(Debug, Clone, Serialize)]
pub struct ImportOutcome {
    pub script_id: String,
    pub target_folder: String,
    pub files_extracted: usize,
    pub changes: bool,
    pub native: bool,
    pub needs_approval: bool,
}

#[derive(Debug, Clone, Serialize)]
pub struct ScriptDropCandidate {
    pub script_id: String,
    pub name: String,
    pub version: String,
    pub author: Option<String>,
    pub lua_api: u32,
    pub changes: bool,
    pub native: bool,
    pub file_count: usize,
    pub already_installed: bool,
    pub existing_version: Option<String>,
    pub existing_disabled: bool,
    pub existing_linked: bool,
    pub has_user_data: bool,
    pub same_location: bool,
    pub target_folder: String,
}

#[derive(Debug, Clone, Serialize)]
pub struct ScriptDropPreview {
    pub source_path: String,
    pub source_kind: String,
    pub scripts: Vec<ScriptDropCandidate>,
}

#[derive(Debug, Clone, Serialize)]
pub struct ScriptInstallItem {
    pub script_id: String,
    pub name: String,
    pub version: String,
    pub target_folder: String,
    pub files_installed: usize,
    pub updated: bool,
    pub preserved_user_data: bool,
    pub changes: bool,
    pub native: bool,
    pub needs_approval: bool,
}

#[derive(Debug, Clone, Serialize)]
pub struct ScriptInstallOutcome {
    pub source_path: String,
    pub installed: Vec<ScriptInstallItem>,
}

#[derive(Debug, Clone, Serialize)]
pub struct RemoveScriptOutcome {
    pub script_id: String,
    pub name: String,
    pub removed_active: bool,
    pub removed_disabled: bool,
}

#[derive(Debug, Clone, Serialize)]
pub struct VscodeOutcome {
    pub luarc_path: String,
    pub types_dir: Option<String>,
    pub launched: bool,
}

#[derive(Debug, Clone, Serialize)]
pub struct DeployOutcome {
    pub script_id: String,
    pub target_folder: String,
    pub files_copied: usize,
    pub sha256: String,
    pub approved_changes: bool,
    pub approved_native: bool,
    pub ini_path: String,
}

pub fn valid_script_id(id: &str) -> bool {
    !id.is_empty()
        && id.len() <= 64
        && !id.eq_ignore_ascii_case("data")
        && id.bytes().all(|b| b.is_ascii_alphanumeric() || b == b'_' || b == b'-')
}

pub(crate) fn read_text_utf8_or_utf16(path: &Path) -> Result<String> {
    let raw = fs::read(path)?;
    if raw.len() >= 2 && ((raw[0] == 0xFF && raw[1] == 0xFE) || (raw[0] == 0xFE && raw[1] == 0xFF)) {
        let be = raw[0] == 0xFE;
        let body = &raw[2..];
        if body.len() % 2 != 0 {
            return Err(Error::new("invalid UTF-16 INI encoding"));
        }
        let u16s: Vec<u16> = body
            .chunks_exact(2)
            .map(|c| if be { u16::from_be_bytes([c[0], c[1]]) } else { u16::from_le_bytes([c[0], c[1]]) })
            .collect();
        return String::from_utf16(&u16s).map_err(|_| Error::new("invalid UTF-16 INI encoding"));
    }
    let slice = raw.strip_prefix(&[0xEF, 0xBB, 0xBF]).unwrap_or(&raw);
    String::from_utf8(slice.to_vec()).map_err(|_| Error::new("INI file is not valid UTF-8"))
}

fn resolve_contained(root: &Path, rel: &str) -> Result<PathBuf> {
    if rel.is_empty() || rel.contains('\0') {
        return Err(Error::new("file path must not be empty"));
    }
    let root_canon = fs::canonicalize(root)?;
    let normalized = rel.replace('\\', "/");
    let rel_path = Path::new(&normalized);
    // A colon is a drive or a hidden stream on Windows, never part of a file name; elsewhere "C:/x" looks relative.
    if rel_path.is_absolute() || normalized.contains(':') {
        return Err(Error::new("absolute paths are not allowed"));
    }
    let mut cleaned = PathBuf::new();
    for comp in rel_path.components() {
        match comp {
            Component::Normal(p) => cleaned.push(p),
            Component::CurDir => {}
            Component::ParentDir | Component::RootDir | Component::Prefix(_) => {
                return Err(Error::new(format!("path {rel:?} escapes the project folder")));
            }
        }
    }
    if cleaned.as_os_str().is_empty() {
        return Err(Error::new("file path must name a file"));
    }
    let target = root_canon.join(&cleaned);
    // Canonicalize the nearest existing ancestor to catch symlink/junction escapes before writing.
    let mut probe = target.as_path();
    while !probe.exists() {
        probe = probe
            .parent()
            .ok_or_else(|| Error::new("invalid parent directory"))?;
    }
    let canon_ancestor = fs::canonicalize(probe)?;
    if !canon_ancestor.starts_with(&root_canon) {
        return Err(Error::new(format!("path {rel:?} escapes via a link")));
    }
    Ok(target)
}

fn collect_files(root: &Path, dir: &Path, out: &mut Vec<String>, ignore_data_dir: bool) -> Result<()> {
    let mut entries: Vec<fs::DirEntry> = fs::read_dir(dir)?.collect::<std::result::Result<_, _>>()?;
    entries.sort_by_key(|e| e.file_name());
    for entry in entries {
        let name = entry.file_name().to_string_lossy().to_string();
        let path = entry.path();
        let meta = fs::symlink_metadata(&path)?;
        if meta.file_type().is_symlink() {
            continue;
        }
        let rel = path
            .strip_prefix(root)
            .map_err(|e| Error::new(e.to_string()))?
            .to_string_lossy()
            .replace('\\', "/");
        if meta.is_dir() {
            let depth0 = dir == root;
            if SKIP_DIRS.iter().any(|d| d.eq_ignore_ascii_case(&name))
                || (ignore_data_dir && depth0 && name.eq_ignore_ascii_case("data"))
            {
                continue;
            }
            collect_files(root, &path, out, ignore_data_dir)?;
        } else if meta.is_file() {
            out.push(rel);
        }
    }
    Ok(())
}

fn is_bundled_data_rel(rel: &str) -> bool {
    let lower = rel.to_ascii_lowercase();
    lower.starts_with("data/catalogs/") || lower.starts_with("data/presets/")
}

fn collect_files_with_bundled_data(root: &Path, out: &mut Vec<String>) -> Result<()> {
    let mut all = Vec::new();
    collect_files(root, root, &mut all, false)?;
    for rel in all {
        let lower = rel.to_ascii_lowercase();
        if !lower.starts_with("data/") || is_bundled_data_rel(&lower) {
            out.push(rel);
        }
    }
    Ok(())
}

pub fn list_files(root: &Path) -> Result<Vec<String>> {
    if !root.is_dir() {
        return Err(Error::new(format!("not a folder: {}", root.display())));
    }
    let mut out = Vec::new();
    collect_files(root, root, &mut out, false)?;
    Ok(out)
}

pub fn read_file(root: &Path, rel: &str) -> Result<String> {
    let target = resolve_contained(root, rel)?;
    let meta = fs::metadata(&target)?;
    if !meta.is_file() {
        return Err(Error::new(format!("{rel} is not a file")));
    }
    if meta.len() > MAX_EDIT_BYTES {
        return Err(Error::new(format!("{rel} exceeds the 2 MiB editor limit")));
    }
    Ok(fs::read_to_string(&target)?)
}

pub fn write_file(root: &Path, rel: &str, content: &str) -> Result<()> {
    let target = resolve_contained(root, rel)?;
    if let Some(parent) = target.parent() {
        fs::create_dir_all(parent)?;
    }
    fs::write(&target, content.as_bytes())?;
    Ok(())
}

/// Computes the exact `"BSX changes v1\n"` SHA-256 hex digest expected by `BSX.Lua.dll`
/// and `tools/bsx-approve.ps1` (ordinal-sorted relative paths excluding top-level `data/`
/// and `settings.ini`).
pub fn changes_sha256(script_dir: &Path) -> Result<String> {
    let mut rels = Vec::new();
    collect_files(script_dir, script_dir, &mut rels, true)?;
    let mut map: BTreeMap<String, Vec<u8>> = BTreeMap::new();
    let mut total: usize = 0;
    for rel in rels {
        if rel.eq_ignore_ascii_case("settings.ini") {
            continue;
        }
        let bytes = fs::read(script_dir.join(&rel))?;
        total = total.saturating_add(bytes.len());
        if total > MAX_HASH_TOTAL {
            return Err(Error::new("script exceeds 8 MiB approval snapshot limit"));
        }
        map.insert(rel, bytes);
    }
    let mut hasher = Sha256::new();
    hasher.update(b"BSX changes v1\n");
    for (name, bytes) in map {
        hasher.update((name.len() as u64).to_le_bytes());
        hasher.update(name.as_bytes());
        hasher.update((bytes.len() as u64).to_le_bytes());
        hasher.update(&bytes);
    }
    let digest = hasher.finalize();
    Ok(digest.iter().map(|b| format!("{b:02x}")).collect())
}

fn manifest_summary(dir: &Path, fallback_id: &str) -> Option<(String, String, u32, bool, bool)> {
    let text = fs::read_to_string(dir.join("script.json")).ok()?;
    let v: Value = serde_json::from_str(&text).ok()?;
    let name = v.get("name")?.as_str().unwrap_or(fallback_id).to_string();
    let version = v.get("version")?.as_str().unwrap_or("0.0.0").to_string();
    let lua_api = v.get("lua_api").and_then(|n| n.as_u64()).unwrap_or(2) as u32;
    let changes = v.get("changes").and_then(|b| b.as_bool()).unwrap_or(false);
    let native = v.get("native").and_then(|b| b.as_bool()).unwrap_or(false);
    Some((name, version, lua_api, changes, native))
}

fn read_installed_dir(
    bin64: &Path,
    dir: &Path,
    enabled: bool,
    ini_text: &str,
    out: &mut Vec<InstalledScript>,
) -> Result<()> {
    if !dir.is_dir() {
        return Ok(());
    }
    let mut entries: Vec<fs::DirEntry> = fs::read_dir(dir)?.collect::<std::result::Result<_, _>>()?;
    entries.sort_by_key(|e| e.file_name());
    for entry in entries {
        let path = entry.path();
        if !path.is_dir() {
            continue;
        }
        let id = entry.file_name().to_string_lossy().to_string();
        if !valid_script_id(&id) {
            continue;
        }
        let Some((name, version, lua_api, changes, native)) = manifest_summary(&path, &id) else {
            continue;
        };
        let digest = if changes || native {
            changes_sha256(&path).ok()
        } else {
            None
        };
        let check_tier = |section: &str, sha_section: &str| -> bool {
            let Some(ref d) = digest else {
                return false;
            };
            read_ini_value(ini_text, section, &id).as_deref() == Some("1")
                && read_ini_value(ini_text, sha_section, &id)
                    .map(|s| s.eq_ignore_ascii_case(d))
                    .unwrap_or(false)
        };
        let approved_changes = !changes || check_tier("Changes", "Changes.SHA256");
        let approved_native = !native || check_tier("Native", "Native.SHA256");
        let missing_caps: Vec<String> = if native {
            Vec::new()
        } else {
            deploy_preflight(&path, bin64)
                .map(|r| r.items.into_iter().filter(|i| !i.ok).map(|i| i.key).collect())
                .unwrap_or_default()
        };
        let needs_approval = !approved_changes || !approved_native;
        out.push(InstalledScript {
            id,
            folder: path.display().to_string(),
            name,
            version,
            lua_api,
            enabled,
            changes,
            native,
            approved_changes,
            approved_native,
            needs_approval,
            missing_caps,
            notes: Vec::new(),
            current_sha256: digest,
        });
    }
    Ok(())
}

pub fn list_installed_scripts(bin64: &Path) -> Result<Vec<InstalledScript>> {
    let bin64 = doctor::normalize_game_path(bin64);
    let scripts_dir = bin64.join("BSX").join("scripts");
    let disabled_dir = bin64.join("BSX").join("scripts_disabled");
    let ini_path = bin64.join("BSX").join("plugins").join("BSX.Lua.dll.ini");
    let ini_text = if ini_path.is_file() {
        read_text_utf8_or_utf16(&ini_path).unwrap_or_default()
    } else {
        String::new()
    };
    let mut out = Vec::new();
    read_installed_dir(&bin64, &scripts_dir, true, &ini_text, &mut out)?;
    read_installed_dir(&bin64, &disabled_dir, false, &ini_text, &mut out)?;
    out.sort_by(|a, b| a.id.cmp(&b.id));
    let notes: Vec<_> = out.iter().map(|s| dependency_notes(s, &out)).collect();
    for (s, notes) in out.iter_mut().zip(notes) {
        s.notes = notes;
    }
    Ok(out)
}

/// Checks requires, optional and conflicts against the scripts that are on. Names of BSX plugins are left to the
/// game: a DLL's plugin name is only known once BSX has loaded it.
fn dependency_notes(script: &InstalledScript, all: &[InstalledScript]) -> Vec<String> {
    let manifest = fs::read_to_string(Path::new(&script.folder).join("script.json")).unwrap_or_default();
    let Ok(manifest) = serde_json::from_str::<Value>(manifest.trim_start_matches('\u{feff}')) else {
        return Vec::new();
    };
    let mut notes = Vec::new();
    if !script.enabled {
        return notes;
    }
    for key in ["requires", "optional", "conflicts"] {
        for text in manifest.get(key).and_then(|v| v.as_array()).into_iter().flatten().filter_map(|v| v.as_str()) {
            let Some(rule) = version_rules::parse(text) else { continue };
            let Some(other) = all.iter().find(|s| s.enabled && s.id == rule.name && s.id != script.id) else {
                if key == "requires" {
                    notes.push(tr("Needs the script {name}, which is missing or turned off.", &[("name", rule.name)]));
                }
                continue;
            };
            let args = [("rule", text.to_string()), ("version", other.version.clone())];
            match (key, rule.matches(&other.version)) {
                ("conflicts", None | Some(true)) => {
                    notes.push(tr("Has a known conflict with {rule}, and version {version} is installed.", &args));
                }
                ("requires", None | Some(false)) => {
                    notes.push(tr("Needs {rule}, but version {version} is installed.", &args));
                }
                ("optional", None | Some(false)) => {
                    notes.push(tr("Is made for {rule}, but version {version} is installed.", &args));
                }
                _ => {}
            }
        }
    }
    notes
}

pub fn set_script_enabled(bin64: &Path, id: &str, enabled: bool) -> Result<InstalledScript> {
    if !valid_script_id(id) {
        return Err(Error::new(format!("invalid script id {id:?}")));
    }
    let bin64 = doctor::normalize_game_path(bin64);
    let active_dir = bin64.join("BSX").join("scripts").join(id);
    let disabled_dir = bin64.join("BSX").join("scripts_disabled").join(id);
    let (src, dst) = if enabled {
        (&disabled_dir, &active_dir)
    } else {
        (&active_dir, &disabled_dir)
    };
    if dst.exists() && !src.exists() {
        // Already in desired state.
    } else if src.is_dir() {
        if dst.exists() {
            return Err(Error::new(format!(
                "cannot move {id}: {} already exists",
                dst.display()
            )));
        }
        if let Some(parent) = dst.parent() {
            fs::create_dir_all(parent)?;
        }
        fs::rename(src, dst)?;
    } else {
        return Err(Error::new(format!("installed script {id:?} was not found")));
    }
    list_installed_scripts(&bin64)?
        .into_iter()
        .find(|s| s.id == id)
        .ok_or_else(|| Error::new(format!("script {id:?} could not be read after moving")))
}

pub fn set_script_approval(bin64: &Path, id: &str, approved: bool) -> Result<InstalledScript> {
    if !valid_script_id(id) {
        return Err(Error::new(format!("invalid script id {id:?}")));
    }
    let bin64 = doctor::normalize_game_path(bin64);
    let active_dir = bin64.join("BSX").join("scripts").join(id);
    let disabled_dir = bin64.join("BSX").join("scripts_disabled").join(id);
    let script_dir = if active_dir.is_dir() {
        active_dir
    } else if disabled_dir.is_dir() {
        disabled_dir
    } else {
        return Err(Error::new(format!("installed script {id:?} was not found")));
    };
    let (_, _, _, changes, native) = manifest_summary(&script_dir, id)
        .ok_or_else(|| Error::new(format!("{id}/script.json is missing required fields")))?;
    if approved {
        crate::check::refuse_oversized(&script_dir)?;
    }
    let sha256 = changes_sha256(&script_dir)?;
    let ini_path = bin64.join("BSX").join("plugins").join("BSX.Lua.dll.ini");
    if let Some(parent) = ini_path.parent() {
        fs::create_dir_all(parent)?;
    }
    let mut ini = if ini_path.is_file() {
        read_text_utf8_or_utf16(&ini_path)?
    } else {
        String::new()
    };
    if approved {
        if changes {
            ini = upsert_ini(&ini, "Changes", id, "1");
            ini = upsert_ini(&ini, "Changes.SHA256", id, &sha256);
        }
        if native {
            ini = upsert_ini(&ini, "Native", id, "1");
            ini = upsert_ini(&ini, "Native.SHA256", id, &sha256);
        }
    } else {
        ini = remove_ini_key(&ini, "Changes", id);
        ini = remove_ini_key(&ini, "Changes.SHA256", id);
        ini = remove_ini_key(&ini, "Native", id);
        ini = remove_ini_key(&ini, "Native.SHA256", id);
    }
    let tmp = ini_path.with_extension("ini.tmp");
    fs::write(&tmp, ini.as_bytes())?;
    fs::rename(&tmp, &ini_path)?;

    list_installed_scripts(&bin64)?
        .into_iter()
        .find(|s| s.id == id)
        .ok_or_else(|| Error::new(format!("script {id:?} could not be read after updating INI")))
}

pub fn approve_with_capabilities(bin64: &Path, id: &str) -> Result<ConsentOutcome> {
    if !valid_script_id(id) {
        return Err(Error::new(format!("invalid script id {id:?}")));
    }
    let bin64 = doctor::normalize_game_path(bin64);
    let active_dir = bin64.join("BSX").join("scripts").join(id);
    let disabled_dir = bin64.join("BSX").join("scripts_disabled").join(id);
    let script_dir = if active_dir.is_dir() {
        active_dir
    } else if disabled_dir.is_dir() {
        disabled_dir
    } else {
        return Err(Error::new(format!("installed script {id:?} was not found")));
    };
    let (_, _, _, changes, native) = manifest_summary(&script_dir, id)
        .ok_or_else(|| Error::new(format!("{id}/script.json is missing required fields")))?;
    if native {
        return Err(Error::new(
            "Native-tier scripts cannot be auto-unlocked here; approve them manually in BSX.Lua.dll.ini",
        ));
    }

    crate::check::refuse_oversized(&script_dir)?;
    let pre = deploy_preflight(&script_dir, &bin64)?;
    let updates: Vec<(String, String)> = pre
        .items
        .into_iter()
        .filter(|i| !i.ok)
        .map(|i| (i.key, i.wanted))
        .collect();
    let enabled_caps: Vec<String> = updates.iter().map(|(k, _)| k.clone()).collect();
    if !updates.is_empty() {
        bsx_config::set(&bin64, &updates)?;
    }
    let script = if changes {
        set_script_approval(&bin64, id, true)?
    } else {
        list_installed_scripts(&bin64)?
            .into_iter()
            .find(|s| s.id == id)
            .ok_or_else(|| Error::new(format!("script {id:?} could not be read after updating INI")))?
    };
    let restart_required = !enabled_caps.is_empty();
    Ok(ConsentOutcome {
        script,
        enabled_caps,
        restart_required,
    })
}

pub fn deploy_and_approve(source_dir: &Path, bin64: &Path, script_id: Option<&str>) -> Result<DeployOutcome> {
    if !source_dir.join("script.json").is_file() {
        return Err(Error::new("source folder has no script.json"));
    }
    let bin64 = doctor::normalize_game_path(bin64);
    let id = match script_id {
        Some(s) => s.trim().to_string(),
        None => source_dir
            .file_name()
            .and_then(|s| s.to_str())
            .unwrap_or("")
            .to_string(),
    };
    if !valid_script_id(&id) {
        return Err(Error::new(format!(
            "script folder name {id:?} must use 1..64 ASCII letters, digits, _ or -"
        )));
    }
    let (_, _, _, changes, native) = manifest_summary(source_dir, &id)
        .ok_or_else(|| Error::new("script.json is missing required name/version fields"))?;
    if changes || native {
        crate::check::refuse_oversized(source_dir)?;
    }

    let target = bin64.join("BSX").join("scripts").join(&id);
    fs::create_dir_all(&target)?;
    let mut files = Vec::new();
    collect_files_with_bundled_data(source_dir, &mut files)?;
    let same_dir = fs::canonicalize(source_dir)
        .and_then(|a| fs::canonicalize(&target).map(|b| a == b))
        .unwrap_or(false);
    let mut copied = 0usize;
    if !same_dir {
        let mut old_files = Vec::new();
        collect_files(&target, &target, &mut old_files, false)?;
        let wanted: BTreeSet<String> = files
            .iter()
            .filter(|rel| {
                let lower = rel.to_ascii_lowercase();
                !lower.ends_with(".tmp") && !lower.ends_with(".zip")
            })
            .cloned()
            .collect();
        for old in old_files {
            let lower = old.to_ascii_lowercase();
            if lower.ends_with(".tmp") || lower.ends_with(".zip") {
                continue;
            }
            if lower.starts_with("data/") && !is_bundled_data_rel(&lower) {
                continue;
            }
            if !wanted.contains(&old) {
                let _ = fs::remove_file(target.join(&old));
            }
        }
        for rel in &files {
            if !wanted.contains(rel) {
                continue;
            }
            let src = source_dir.join(rel);
            let dst = target.join(rel);
            if let Some(parent) = dst.parent() {
                fs::create_dir_all(parent)?;
            }
            fs::copy(&src, &dst)?;
            copied += 1;
        }
    }

    let sha256 = changes_sha256(&target)?;
    let ini_path = bin64.join("BSX").join("plugins").join("BSX.Lua.dll.ini");
    if changes || native {
        if let Some(parent) = ini_path.parent() {
            fs::create_dir_all(parent)?;
        }
        let mut ini = if ini_path.is_file() {
            read_text_utf8_or_utf16(&ini_path)?
        } else {
            String::new()
        };
        if changes {
            ini = upsert_ini(&ini, "Changes", &id, "1");
            ini = upsert_ini(&ini, "Changes.SHA256", &id, &sha256);
        }
        if native {
            ini = upsert_ini(&ini, "Native", &id, "1");
            ini = upsert_ini(&ini, "Native.SHA256", &id, &sha256);
        }
        let tmp = ini_path.with_extension("ini.tmp");
        fs::write(&tmp, ini.as_bytes())?;
        fs::rename(&tmp, &ini_path)?;
    }

    Ok(DeployOutcome {
        script_id: id,
        target_folder: target.display().to_string(),
        files_copied: copied,
        sha256,
        approved_changes: changes,
        approved_native: native,
        ini_path: ini_path.display().to_string(),
    })
}

#[derive(Debug, Clone, Serialize)]
pub struct GalleryExample {
    pub id: String,
    pub name: String,
    pub summary: String,
    pub source_dir: String,
    pub lua_api: u32,
    pub changes: bool,
    pub native: bool,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize, Deserialize, Default)]
#[serde(rename_all = "snake_case")]
pub enum ExportLayout {
    #[default]
    Bin64Root,
    BsxScripts,
}

#[derive(Debug, Clone, Serialize)]
pub struct ExportOutcome {
    pub zip_path: String,
    pub script_id: String,
    pub files_packed: usize,
    pub bytes: u64,
    pub layout: String,
    pub warnings: Vec<String>,
    pub nexus_bbcode: String,
    pub nexus_markdown: String,
    pub enroll_command: String,
}

#[derive(Debug, Clone, Serialize)]
pub struct PreflightItem {
    pub key: String,
    pub file: String,
    pub section: String,
    pub ini_key: String,
    pub wanted: String,
    pub current: String,
    pub ok: bool,
    pub reason: String,
}

#[derive(Debug, Clone, Serialize)]
pub struct PreflightReport {
    pub items: Vec<PreflightItem>,
    pub missing_count: usize,
}

#[derive(Debug, Clone, Serialize)]
pub struct OfflineScriptSummary {
    pub folder: String,
    pub name: String,
    pub state: String,
    pub detail: String,
}

#[derive(Debug, Clone, Serialize)]
pub struct OfflinePanelSummary {
    pub owner: String,
    pub title: String,
    pub widgets: u32,
    pub max_widgets: u32,
}

#[derive(Debug, Clone, Serialize)]
pub struct OfflineTestOutcome {
    pub ok: bool,
    pub exit_code: i32,
    pub runner_path: String,
    pub duration_ms: u64,
    pub scripts: Vec<OfflineScriptSummary>,
    pub panels: Vec<OfflinePanelSummary>,
    pub lines: Vec<String>,
}

const FEATURED_EXAMPLES: &[(&str, &str)] = &[
    ("dps_meter", "Safe combat DPS meter, floating combat text, and 3D nameplates with manual exclusions & buff filters"),
    ("custom_ui_showcase", "BSX Custom UI showcase (bsx.ui/1) with Obsidian Gold drawer, circular progress ring HUD, and radial quick-action wheel"),
    ("camera_gamepad_studio", "API 9 interactive TPS camera rig, FOV, turn speed, and right-stick gamepad curve/deadzone studio"),
    ("adaptive_hud_demo", "API 9 native HUD panel toggle, style class, float property, and letterbox controller"),
    ("havok_physics_ragdoll_blood", "API 9 4-tab Havok physics, destruction, active ragdolls, blood/gore, combat & profile manager"),
    ("crimson_frame", "Crimson Frame: API 9 4-tab Photo Studio with 4,806 catalog entries, timeline scrub, 19-bone gizmo/IK, Studio Lights, wind/cloth, grid & presets"),
    ("zero_code_camera_pack", "Data-only tweaks.json v6 mod tuning TPS camera rig and right-stick gamepad feel with zero Lua"),
    ("zero_code_hud_pack", "Data-only tweaks.json v6 mod configuring letterbox and hidden native HUD panels"),
    ("zero_code_blood_physics_pack", "Data-only tweaks.json v6 mod for persistent blood decals, ground pools, ragdolls, and debris physics"),
    ("godmode_sandbox", "Standalone sandbox & invulnerability panel (God Mode, infinite stamina/MP, no fall damage, Free Fly)"),
    ("world_controller", "Time dial, volumetric weather presets & fine-tuning, time scale, waypoints, map pin, raycast TP, and Quick Menu"),
    ("auto_potion_lifesaver", "Searchable bag food/consumable picker with low-HP auto-eat and fallback"),
    ("resume_anywhere", "Save exact XYZ/weather location to JSON & CoSave and warp back with raycast surface snap"),
    ("fast_travel_bookmarks", "Saved world coordinate bookmarks with live search, teleport, and clipboard sharing"),
    ("fishing_gathering_qol", "Cozy life-skill catch/gather multipliers, instant interact, and Dragon Anywhere toggles"),
    ("combat_overhaul_kit", "API 8 combat overhaul kit for tempo, hitstop, knockback, life steal, groggy, buffs, regen, audio & render"),
    ("api7_showcase", "API 7 showcase for UI/4 tables/tweens/audio, recipes v4, wind/fishing/pet domains, and passive events"),
    ("world_explorer_api6", "API 6 tabbed browser for all 7 tables, active buffs/quests/factions/sublevels/dyes, and cooldown/loot hooks"),
    ("multi_file_kit", "Modular multi-file script using require(), bsx.json, sandboxed bsx.fs, UI v3 tabs/colors, and Draw v2 scaling"),
    ("zero_code_balance_pack", "Data-only tweaks.json v5 mod (item/store/buff/recipe rows, gameplay scales, composable hooks, zero Lua)"),
    ("smart_town_sprint", "Visual Flow Builder example boosting town movement speed when out of combat"),
    ("wardrobe_presets", "API 6 appearance export/apply JSON slots with equipped dyes, visual items, and town auto-apply"),
    ("gameplay_tweaks", "Combat, camera FOV, stamina/MP/ammo/item tweaks, craft cost, map zoom, mini HUD, and bag manager"),
    ("appearance_studio", "Live outfit & appearance part visibility overrides, equipped gear, and JSON presets"),
    ("hud_overlay", "Schema-driven bsx.ui.mcm menu, camera world_to_screen projection, and 2D bsx.draw foreground overlay"),
    ("player_toolkit", "Live HP/Stamina/MP bars, full item catalog/spawner, and copper/silver adder"),
    ("world_inspector", "Live nearby actor & stat monitor with localized actor names"),
    ("spellcraft_enchants", "Experimental Test: native .effect weapon VFX enchantments and 3D blade socket gizmo"),
    ("smart_memory_trim", "Safe working-set RAM trimmer on world entry, title screen, Alt-Tab idle, or threshold"),
    ("load_profiler", "Load-time timing breakdown and CSV history panel"),
    ("perf_hud", "Lightweight viewport, FPS, 1% low, and RAM performance HUD"),
    ("fastload_qol", "FastLoad companion QoL with loading audio, instant interact, and quick-freeze"),
    ("waypoints", "Save/load named world teleport waypoints to BSX CoSave"),
    ("weapon_watch", "React cleanly to weapon swaps and equipment requests"),
    ("weather_dial", "Cycle precipitation and climate presets on hotkeys"),
    ("api4_panel", "Minimal two-section BSX Overlay UI v2 starter panel"),
    ("heal_hotkey", "Heal on a configurable hotkey using ServerCommands"),
    ("first_mod", "Hello-world BSX Lua script with frame logger"),
];

fn push_lua_dirs(roots: &mut Vec<PathBuf>, base: &Path) {
    for rel in ["bsx/lua/examples", "bsx/lua/cookbook"] {
        let p = base.join(rel);
        if p.is_dir() && !roots.contains(&p) {
            roots.push(p);
        }
    }
}

fn example_roots(sdk: Option<&Path>) -> Vec<PathBuf> {
    let mut roots = Vec::new();
    if let Some(s) = sdk {
        push_lua_dirs(&mut roots, s);
        let p2 = s.join("examples").join("lua");
        if p2.is_dir() && !roots.contains(&p2) {
            roots.push(p2);
        }
    }
    if let Ok(exe) = std::env::current_exe() {
        if let Some(dir) = exe.parent() {
            push_lua_dirs(&mut roots, &dir.join("resources"));
            for anc in dir.ancestors().take(4) {
                push_lua_dirs(&mut roots, anc);
            }
        }
    }
    if let Ok(cwd) = std::env::current_dir() {
        for base in [Some(cwd.as_path()), cwd.parent(), cwd.parent().and_then(|p| p.parent())] {
            if let Some(b) = base {
                push_lua_dirs(&mut roots, b);
            }
        }
    }
    #[cfg(debug_assertions)]
    {
        let repo = PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("../..");
        push_lua_dirs(&mut roots, &repo);
    }
    roots
}

fn read_example_summary(dir: &Path, id: &str) -> String {
    if let Some((_, curated)) = FEATURED_EXAMPLES.iter().find(|(eid, _)| *eid == id) {
        return (*curated).to_string();
    }
    for rel in ["README.md", "main.lua"] {
        if let Ok(txt) = fs::read_to_string(dir.join(rel)) {
            for line in txt.lines().take(6) {
                let s = line.trim().trim_start_matches("--").trim_start_matches('#').trim();
                if !s.is_empty() && !s.starts_with("SPDX") && !s.starts_with("!") {
                    return s.chars().take(120).collect();
                }
            }
        }
    }
    format!("BSX Lua example ({id})")
}

pub fn list_gallery_examples(sdk: Option<&Path>) -> Vec<GalleryExample> {
    let mut out = Vec::new();
    let mut seen = BTreeSet::new();
    let roots = example_roots(sdk);
    // Pass 1: curated featured order across all roots (examples + cookbook).
    for &(fid, _) in FEATURED_EXAMPLES {
        if seen.contains(fid) {
            continue;
        }
        for root in &roots {
            let p = root.join(fid);
            if let Some((name, _, lua_api, changes, native)) = manifest_summary(&p, fid) {
                seen.insert(fid.to_string());
                out.push(GalleryExample {
                    id: fid.to_string(),
                    name,
                    summary: read_example_summary(&p, fid),
                    source_dir: p.display().to_string(),
                    lua_api,
                    changes,
                    native,
                });
                break;
            }
        }
    }
    // Pass 2: any remaining valid folders.
    for root in &roots {
        if let Ok(rd) = fs::read_dir(root) {
            let mut entries: Vec<_> = rd.flatten().collect();
            entries.sort_by_key(|e| e.file_name());
            for entry in entries {
                let p = entry.path();
                if !p.is_dir() {
                    continue;
                }
                let eid = entry.file_name().to_string_lossy().to_string();
                if !valid_script_id(&eid) || seen.contains(&eid) {
                    continue;
                }
                if let Some((name, _, lua_api, changes, native)) = manifest_summary(&p, &eid) {
                    seen.insert(eid.clone());
                    out.push(GalleryExample {
                        id: eid.clone(),
                        name,
                        summary: read_example_summary(&p, &eid),
                        source_dir: p.display().to_string(),
                        lua_api,
                        changes,
                        native,
                    });
                }
            }
        }
    }
    if out.is_empty() {
        for (id, name, summary, api, chg) in [
            ("template:gameplay", "Gameplay Starter", "Interact, durability, gather, and damage starter panel", 4, true),
            ("template:panel", "Overlay Panel Starter", "Live position HUD panel with BSX Overlay v2 controls", 4, false),
            ("template:tweak_pack", "Zero-Code Tweak Pack", "Data-only tweaks.json v5 balance pack with zero Lua", 8, true),
            ("template:visual_flow", "Visual Flow Starter", "Visual Flow Builder starter with flow.json -> main.lua", 5, true),
            ("template:custom_ui", "Custom UI Mod (Visual Builder)", "Declarative bsx.ui/1 starter with ui.json + main.lua", 4, false),
            ("template:basic", "Minimal Hello World", "Clean Lua script with world_ready and save_load hooks", 1, false),
        ] {
            out.push(GalleryExample {
                id: id.to_string(),
                name: name.to_string(),
                summary: summary.to_string(),
                source_dir: id.to_string(),
                lua_api: api,
                changes: chg,
                native: false,
            });
        }
    }
    out
}

pub fn clone_gallery_example(
    sdk: Option<&Path>,
    example_id: &str,
    dest_parent: &Path,
    new_name: &str,
    author: &str,
) -> Result<scaffold::Created> {
    let clean_name = new_name.trim();
    if clean_name.is_empty() {
        return Err(Error::new("give the mod a name"));
    }
    if let Some(tpl) = example_id.strip_prefix("template:") {
        return scaffold::create(&scaffold::Options {
            flavor: scaffold::Flavor::Lua,
            name: clean_name.to_string(),
            author: author.trim().to_string(),
            parent: dest_parent.to_path_buf(),
            sdk: sdk.map(PathBuf::from),
            template: Some(tpl.to_string()),
            features: None,
        });
    }
    let examples = list_gallery_examples(sdk);
    let found = examples
        .into_iter()
        .find(|e| e.id == example_id && !e.source_dir.starts_with("template:"))
        .ok_or_else(|| Error::new(format!("unknown or missing BSX example {example_id:?}")))?;
    let src = PathBuf::from(&found.source_dir);
    let mut key = slug(clean_name).replace('-', "_");
    if key.is_empty() || !valid_script_id(&key) {
        key = format!("{}_copy", found.id);
    }
    let dest = dest_parent.join(&key);
    if dest.exists() && fs::read_dir(&dest).map(|mut d| d.next().is_some()).unwrap_or(true) {
        return Err(Error::new(format!(
            "{} already exists and isn't empty; choose another name or folder",
            dest.display()
        )));
    }
    let mut files = Vec::new();
    collect_files_with_bundled_data(&src, &mut files)?;
    fs::create_dir_all(&dest)?;
    let mut copied = Vec::new();
    for rel in files {
        if rel.ends_with(".tmp") || rel.ends_with(".zip") {
            continue;
        }
        let s_path = src.join(&rel);
        let d_path = dest.join(&rel);
        if let Some(parent) = d_path.parent() {
            fs::create_dir_all(parent)?;
        }
        if rel == "script.json" {
            let text = fs::read_to_string(&s_path)?;
            if let Ok(mut v) = serde_json::from_str::<Value>(&text) {
                if let Some(obj) = v.as_object_mut() {
                    obj.insert("name".into(), Value::String(clean_name.to_string()));
                    if !author.trim().is_empty() {
                        obj.insert("author".into(), Value::String(author.trim().to_string()));
                    }
                }
                fs::write(&d_path, serde_json::to_string_pretty(&v).map_err(|e| Error::new(e.to_string()))?)?;
            } else {
                fs::copy(&s_path, &d_path)?;
            }
        } else {
            fs::copy(&s_path, &d_path)?;
        }
        copied.push(rel);
    }
    Ok(scaffold::Created {
        folder: dest.display().to_string(),
        files: copied,
        next_steps: vec![
            format!("Edit main.lua or script.json in {}.", dest.display()),
            "Run Check, then Deploy & Approve to test in Crimson Desert\\bin64.".into(),
        ],
    })
}

fn write_zip_bundle(out_zip: &Path, entries: &[(String, Vec<u8>)]) -> Result<u64> {
    struct CdRecord {
        name: Vec<u8>,
        crc: u32,
        comp_size: u32,
        uncomp_size: u32,
        offset: u32,
        method: u16,
    }
    let mut buf: Vec<u8> = Vec::new();
    let mut cd: Vec<CdRecord> = Vec::with_capacity(entries.len());

    for (name, data) in entries {
        let name_bytes = name.as_bytes();
        if data.len() > u32::MAX as usize || name_bytes.len() > u16::MAX as usize {
            return Err(Error::new(format!("{name} exceeds ZIP entry size limit")));
        }
        let mut crc_calc = Crc::new();
        crc_calc.update(data);
        let crc = crc_calc.sum();

        let mut encoder = DeflateEncoder::new(Vec::new(), Compression::default());
        encoder.write_all(data)?;
        let compressed = encoder.finish()?;
        let (method, payload): (u16, &[u8]) = if compressed.len() < data.len() {
            (8u16, &compressed)
        } else {
            (0u16, data.as_slice())
        };
        let offset = u32::try_from(buf.len()).map_err(|_| Error::new("ZIP archive exceeds 4 GiB"))?;

        // Local file header (30 bytes + name)
        buf.extend_from_slice(&0x04034B50u32.to_le_bytes());
        buf.extend_from_slice(&20u16.to_le_bytes()); // version needed 2.0
        buf.extend_from_slice(&0x0800u16.to_le_bytes()); // UTF-8 filename flag
        buf.extend_from_slice(&method.to_le_bytes());
        buf.extend_from_slice(&0u16.to_le_bytes()); // mtime
        buf.extend_from_slice(&0x5421u16.to_le_bytes()); // mdate (2022-01-01)
        buf.extend_from_slice(&crc.to_le_bytes());
        buf.extend_from_slice(&(payload.len() as u32).to_le_bytes());
        buf.extend_from_slice(&(data.len() as u32).to_le_bytes());
        buf.extend_from_slice(&(name_bytes.len() as u16).to_le_bytes());
        buf.extend_from_slice(&0u16.to_le_bytes()); // extra len
        buf.extend_from_slice(name_bytes);
        buf.extend_from_slice(payload);

        cd.push(CdRecord {
            name: name_bytes.to_vec(),
            crc,
            comp_size: payload.len() as u32,
            uncomp_size: data.len() as u32,
            offset,
            method,
        });
    }

    let cd_offset = u32::try_from(buf.len()).map_err(|_| Error::new("ZIP archive exceeds 4 GiB"))?;
    for rec in &cd {
        buf.extend_from_slice(&0x02014B50u32.to_le_bytes());
        buf.extend_from_slice(&20u16.to_le_bytes()); // version made by
        buf.extend_from_slice(&20u16.to_le_bytes()); // version needed
        buf.extend_from_slice(&0x0800u16.to_le_bytes()); // UTF-8
        buf.extend_from_slice(&rec.method.to_le_bytes());
        buf.extend_from_slice(&0u16.to_le_bytes());
        buf.extend_from_slice(&0x5421u16.to_le_bytes());
        buf.extend_from_slice(&rec.crc.to_le_bytes());
        buf.extend_from_slice(&rec.comp_size.to_le_bytes());
        buf.extend_from_slice(&rec.uncomp_size.to_le_bytes());
        buf.extend_from_slice(&(rec.name.len() as u16).to_le_bytes());
        buf.extend_from_slice(&0u16.to_le_bytes()); // extra
        buf.extend_from_slice(&0u16.to_le_bytes()); // comment
        buf.extend_from_slice(&0u16.to_le_bytes()); // disk
        buf.extend_from_slice(&0u16.to_le_bytes()); // internal attrs
        buf.extend_from_slice(&0u32.to_le_bytes()); // external attrs
        buf.extend_from_slice(&rec.offset.to_le_bytes());
        buf.extend_from_slice(&rec.name);
    }
    let cd_size = (buf.len() as u32) - cd_offset;
    let count = u16::try_from(cd.len()).map_err(|_| Error::new("too many files in ZIP"))?;
    buf.extend_from_slice(&0x06054B50u32.to_le_bytes());
    buf.extend_from_slice(&0u16.to_le_bytes());
    buf.extend_from_slice(&0u16.to_le_bytes());
    buf.extend_from_slice(&count.to_le_bytes());
    buf.extend_from_slice(&count.to_le_bytes());
    buf.extend_from_slice(&cd_size.to_le_bytes());
    buf.extend_from_slice(&cd_offset.to_le_bytes());
    buf.extend_from_slice(&0u16.to_le_bytes()); // comment len

    if let Some(parent) = out_zip.parent() {
        fs::create_dir_all(parent)?;
    }
    let tmp = out_zip.with_extension("zip.tmp");
    fs::write(&tmp, &buf)?;
    if out_zip.exists() {
        let _ = fs::remove_file(out_zip);
    }
    fs::rename(&tmp, out_zip)?;
    Ok(buf.len() as u64)
}

fn is_valid_text_override_lang(raw: &str) -> bool {
    let trimmed = raw.trim_matches(|c| c == ' ' || c == '\t');
    if trimmed == "*" {
        return true;
    }
    let up: String = trimmed
        .chars()
        .map(|c| if c == '_' { '-' } else { c.to_ascii_uppercase() })
        .collect();
    matches!(
        up.as_str(),
        "ENG" | "GER" | "FRE" | "SPA-ES" | "SPA-MX" | "ITA" | "POL" | "POR-BR"
        | "RUS" | "TUR" | "JPN" | "KOR" | "ZHO-CN" | "ZHO-TW" | "ARA"
        | "EN" | "DE" | "FR" | "ES-ES" | "ES-MX" | "IT" | "PL" | "PT-BR"
        | "RU" | "TR" | "JA" | "KO" | "ZH-CN" | "ZH-TW" | "AR"
    )
}

fn tweaks_requires_server_commands(path: &Path) -> bool {
    let Ok(raw) = fs::read_to_string(path) else {
        return true;
    };
    let text = raw.strip_prefix('\u{feff}').unwrap_or(&raw);
    let Ok(v) = serde_json::from_str::<Value>(text) else {
        return true;
    };
    let Some(obj) = v.as_object() else {
        return true;
    };
    obj.keys()
        .any(|k| !matches!(k.as_str(), "schema_version" | "description" | "strings"))
}

pub(crate) fn validate_tweaks_file(source_dir: &Path, warnings: &mut Vec<String>) {
    let tweaks_path = source_dir.join("tweaks.json");
    if !tweaks_path.is_file() {
        return;
    }
    let Ok(raw) = fs::read_to_string(&tweaks_path) else {
        warnings.push("[Warn] tweaks.json: could not read file".into());
        return;
    };
    let text = raw.strip_prefix('\u{feff}').unwrap_or(&raw);
    let v: Value = match serde_json::from_str(text) {
        Ok(v) => v,
        Err(e) => {
            warnings.push(format!("[Warn] tweaks.json: invalid JSON ({e})"));
            return;
        }
    };
    let Some(obj) = v.as_object() else {
        warnings.push("[Warn] tweaks.json: root must be a JSON object".into());
        return;
    };
    if let Some(sv) = obj.get("schema_version") {
        let ok = sv.as_u64().map(|n| (1..=7).contains(&n)).unwrap_or(false);
        if !ok {
            warnings.push("[Warn] tweaks.json: schema_version must be 1..7".into());
        }
    }
    for k in obj.keys() {
        if !matches!(
            k.as_str(),
            "schema_version" | "description" | "items" | "gameplay" | "hooks" | "stores"
            | "buffs" | "craft_tools" | "recipes" | "camera" | "gamepad" | "hud" | "blood"
            | "physics" | "strings"
        ) {
            warnings.push(format!("[Warn] tweaks.json: unknown key {k:?}"));
        }
    }
    if let Some(items) = obj.get("items") {
        if let Some(map) = items.as_object() {
            if map.len() > 256 {
                warnings.push("[Warn] tweaks.json: items exceeds 256-row limit".into());
            }
            for (row_s, entry) in map {
                if row_s.parse::<u16>().is_err() {
                    warnings.push(format!("[Warn] tweaks.json: invalid item row key {row_s:?} (expected 0..65535)"));
                    continue;
                }
                if let Some(eobj) = entry.as_object() {
                    for (fk, fv) in eobj {
                        if fk == "name" || fk == "note" { continue; }
                        let valid = match fk.as_str() {
                            "max_stack" => fv.as_u64().is_some_and(|v| (1..=1_000_000_000).contains(&v)),
                            "max_durability" => fv.as_u64().is_some_and(|v| v <= 65535),
                            "cooldown_ms" => fv.as_u64().is_some_and(|v| v <= 3_600_000),
                            _ => false,
                        };
                        if !valid {
                            warnings.push(format!("[Warn] tweaks.json: item {row_s} invalid field {fk:?}"));
                        }
                    }
                } else {
                    warnings.push(format!("[Warn] tweaks.json: item {row_s} must be an object"));
                }
            }
        } else {
            warnings.push("[Warn] tweaks.json: 'items' must be an object".into());
        }
    }
    if let Some(stores) = obj.get("stores") {
        if let Some(map) = stores.as_object() {
            if map.len() > 256 {
                warnings.push("[Warn] tweaks.json: stores exceeds 256-row limit".into());
            }
            for (row_s, entry) in map {
                if row_s.parse::<u16>().is_err() {
                    warnings.push(format!("[Warn] tweaks.json: invalid store row key {row_s:?} (expected 0..65535)"));
                    continue;
                }
                let Some(sobj) = entry.as_object() else {
                    warnings.push(format!("[Warn] tweaks.json: store {row_s} must be an object"));
                    continue;
                };
                for (fk, fv) in sobj {
                    if fk == "name" || fk == "note" { continue; }
                    let valid = match fk.as_str() {
                        "sell_percents" => fv.as_u64().is_some_and(|v| v <= 10_000),
                        "sellable_stock_count" | "buyable_stock_count" =>
                            fv.as_i64().is_some_and(|v| (-1..=1_000_000).contains(&v)),
                        "is_blocked" | "fixed_price" => fv.is_boolean(),
                        "reset_day" => fv.as_u64().is_some_and(|v| v <= 365),
                        "reset_hour" => fv.as_u64().is_some_and(|v| v <= 23),
                        _ => false,
                    };
                    if !valid {
                        warnings.push(format!("[Warn] tweaks.json: store {row_s} invalid field {fk:?}"));
                    }
                }
            }
        } else {
            warnings.push("[Warn] tweaks.json: 'stores' must be an object".into());
        }
    }
    if let Some(buffs) = obj.get("buffs") {
        if let Some(map) = buffs.as_object() {
            if map.len() > 256 {
                warnings.push("[Warn] tweaks.json: buffs exceeds 256-row limit".into());
            }
            for (row_s, entry) in map {
                if row_s.parse::<u16>().is_err() {
                    warnings.push(format!("[Warn] tweaks.json: invalid buff row key {row_s:?} (expected 0..65535)"));
                    continue;
                }
                let Some(bobj) = entry.as_object() else {
                    warnings.push(format!("[Warn] tweaks.json: buff {row_s} must be an object"));
                    continue;
                };
                for (fk, fv) in bobj {
                    if fk == "name" || fk == "note" { continue; }
                    let valid = match fk.as_str() {
                        "min_level" | "max_level" => fv.as_u64().is_some_and(|v| v <= 1000),
                        "use_global_timer" => fv.is_boolean(),
                        _ => false,
                    };
                    if !valid {
                        warnings.push(format!("[Warn] tweaks.json: buff {row_s} invalid field {fk:?}"));
                    }
                }
            }
        } else {
            warnings.push("[Warn] tweaks.json: 'buffs' must be an object".into());
        }
    }
    if let Some(tools) = obj.get("craft_tools") {
        if let Some(map) = tools.as_object() {
            if map.len() > 256 {
                warnings.push("[Warn] tweaks.json: craft_tools exceeds 256-row limit".into());
            }
            for (row_s, entry) in map {
                if row_s.parse::<u16>().is_err() {
                    warnings.push(format!("[Warn] tweaks.json: invalid craft_tool row key {row_s:?} (expected 0..65535)"));
                    continue;
                }
                let Some(tobj) = entry.as_object() else {
                    warnings.push(format!("[Warn] tweaks.json: craft_tool {row_s} must be an object"));
                    continue;
                };
                for (fk, fv) in tobj {
                    if fk == "name" || fk == "note" { continue; }
                    let valid = match fk.as_str() {
                        "is_blocked" => fv.is_boolean(),
                        "fail_item_row" => fv.as_u64().is_some_and(|v| v <= 65535),
                        _ => false,
                    };
                    if !valid {
                        warnings.push(format!("[Warn] tweaks.json: craft_tool {row_s} invalid field {fk:?}"));
                    }
                }
            }
        } else {
            warnings.push("[Warn] tweaks.json: 'craft_tools' must be an object".into());
        }
    }
    if let Some(recipes) = obj.get("recipes") {
        if let Some(map) = recipes.as_object() {
            if map.len() > 512 {
                warnings.push("[Warn] tweaks.json: recipes exceeds 512-row limit".into());
            }
            let valid_slot_counts = |fv: &Value| -> bool {
                let Some(sm) = fv.as_object() else { return false; };
                sm.iter().all(|(sk, sv)| {
                    !sk.is_empty()
                        && sk.bytes().all(|b| b.is_ascii_digit())
                        && sk.parse::<u32>().is_ok_and(|slot| slot < 32)
                        && sv.as_u64().is_some_and(|n| n <= 1_000_000_000)
                })
            };
            for (row_s, entry) in map {
                let valid_row = row_s.parse::<u16>().is_ok()
                    || row_s.strip_prefix("key:").is_some_and(|ks| {
                        !ks.is_empty()
                            && ks.bytes().all(|b| b.is_ascii_digit())
                            && ks.parse::<u32>().is_ok()
                    });
                if !valid_row {
                    warnings.push(format!("[Warn] tweaks.json: invalid recipe row key {row_s:?} (expected 0..65535 or key:<u32>)"));
                    continue;
                }
                let Some(robj) = entry.as_object() else {
                    warnings.push(format!("[Warn] tweaks.json: recipe {row_s} must be an object"));
                    continue;
                };
                for (fk, fv) in robj {
                    if fk == "name" || fk == "note" { continue; }
                    let valid = match fk.as_str() {
                        "craft_tool_row" | "required_knowledge_row" => fv.as_u64().is_some_and(|v| v <= 65535),
                        "apply_enchant_level" => fv.is_boolean(),
                        "material_count_scale" => fv.as_f64().is_some_and(|v| (0.0..=10.0).contains(&v)),
                        "fixed_material_counts" | "group_material_counts" => valid_slot_counts(fv),
                        _ => false,
                    };
                    if !valid {
                        warnings.push(format!("[Warn] tweaks.json: recipe {row_s} invalid field {fk:?}"));
                    }
                }
            }
        } else {
            warnings.push("[Warn] tweaks.json: 'recipes' must be an object".into());
        }
    }
    if let Some(strings) = obj.get("strings") {
        if let Some(lmap) = strings.as_object() {
            let mut total_strings = 0usize;
            let mut warned_limit = false;
            for (lang_key, cat_val) in lmap {
                if !is_valid_text_override_lang(lang_key) {
                    warnings.push(format!("[Warn] tweaks.json: strings language {lang_key:?} is unsupported"));
                    continue;
                }
                let Some(cmap) = cat_val.as_object() else {
                    warnings.push(format!("[Warn] tweaks.json: strings[{lang_key:?}] must be an object"));
                    continue;
                };
                for (cat_key, entry_val) in cmap {
                    let valid_cat = !cat_key.is_empty()
                        && cat_key.bytes().all(|b| b.is_ascii_digit())
                        && cat_key.parse::<u8>().is_ok_and(|c| c <= 60);
                    if !valid_cat {
                        warnings.push(format!("[Warn] tweaks.json: strings category {cat_key:?} must be 0..60"));
                        continue;
                    }
                    let Some(emap) = entry_val.as_object() else {
                        warnings.push(format!("[Warn] tweaks.json: strings[{lang_key:?}][{cat_key:?}] must be an object"));
                        continue;
                    };
                    for (id_key, text_val) in emap {
                        let valid_id = !id_key.is_empty()
                            && id_key.bytes().all(|b| b.is_ascii_digit())
                            && id_key.parse::<u64>().is_ok_and(|id| id > 0);
                        if !valid_id {
                            warnings.push(format!("[Warn] tweaks.json: strings key {id_key:?} must be a positive uint64"));
                            continue;
                        }
                        if !text_val.as_str().is_some_and(|s| s.len() <= 8192) {
                            warnings.push(format!("[Warn] tweaks.json: strings entry {id_key:?} must be a string <= 8192 bytes"));
                            continue;
                        }
                        total_strings += 1;
                        if total_strings > 16384 && !warned_limit {
                            warnings.push("[Warn] tweaks.json: strings exceeds 16384-entry limit".into());
                            warned_limit = true;
                        }
                    }
                }
            }
        } else {
            warnings.push("[Warn] tweaks.json: 'strings' must be an object".into());
        }
    }
    if let Some(gp) = obj.get("gameplay") {
        if let Some(map) = gp.as_object() {
            for (gk, gv) in map {
                if gk == "note" { continue; }
                let valid = match gk.as_str() {
                    "damage_dealt" => gv.as_f64().is_some_and(|n| (0.0..=20.0).contains(&n)),
                    "damage_taken" | "stamina_cost_scale" | "mp_cost_scale" | "shop_price_scale"
                    | "wind_scale" | "conquest_gauge_scale" | "knockback_scale" =>
                        gv.as_f64().is_some_and(|n| (0.0..=5.0).contains(&n)),
                    "craft_cost_scale" | "durability_wear" | "menu_time_scale" | "life_steal" =>
                        gv.as_f64().is_some_and(|n| (0.0..=1.0).contains(&n)),
                    "attack_speed_scale" | "move_speed_stat_scale" =>
                        gv.as_f64().is_some_and(|n| (0.25..=3.0).contains(&n)),
                    "action_speed_scale" =>
                        gv.as_f64().is_some_and(|n| (0.1..=3.0).contains(&n)),
                    "resolution_scale" =>
                        gv.as_f64().is_some_and(|n| (0.25..=2.0).contains(&n)),
                    "gather_multiplier" => gv.as_u64().is_some_and(|n| (1..=10).contains(&n)),
                    "fish_catch_multiplier" | "bug_catch_multiplier" =>
                        gv.as_u64().is_some_and(|n| (1..=100).contains(&n)),
                    "skill_xp_multiplier" =>
                        gv.as_f64().is_some_and(|n| (0.0..=100.0).contains(&n)),
                    "day_speed" =>
                        gv.as_f64().is_some_and(|n| (0.0..=20.0).contains(&n)),
                    "interact_hold" => gv.as_f64().is_some_and(|n| (0.0..=5.0).contains(&n)),
                    "parry_window_scale" => gv.as_f64().is_some_and(|n| (0.5..=5.0).contains(&n)),
                    "jump_scale" => gv.as_f64().is_some_and(|n| (0.1..=5.0).contains(&n)),
                    "parry_range_scale" => gv.as_f64().is_some_and(|n| (0.25..=5.0).contains(&n)),
                    "move_speed" | "trap_chance_scale" =>
                        gv.as_f64().is_some_and(|n| (if gk == "move_speed" { 0.1 } else { 0.0 }..=10.0).contains(&n)),
                    "boss_rush_limit_scale" => gv.as_f64().is_some_and(|n| (0.25..=10.0).contains(&n)),
                    "fly_speed" => gv.as_f64().is_some_and(|n| (5.0..=200.0).contains(&n)),
                    "game_speed" => gv.as_f64().is_some_and(|n| (0.05..=5.0).contains(&n)),
                    "infinite_items" => gv.as_u64().is_some_and(|n| n <= 2),
                    "ammo_saving" | "flight_freedom" | "no_timewrap_cooldown" | "stealth" | "no_wanted"
                    | "ignore_wanted_surcharge" | "trails_enabled" | "pet_loose_loot_blocked"
                    | "pet_body_loot_blocked" | "minigame_ban_bypass" | "dragon_anywhere"
                    | "mount_display_stamina_lock" | "fast_travel_anywhere" | "no_fall_damage" =>
                        gv.is_boolean(),
                    "item_cooldown_scale" | "groggy_scale" | "hp_regen_scale"
                    | "stamina_regen_scale" | "mp_regen_scale" =>
                        gv.as_f64().is_some_and(|n| (0.0..=10.0).contains(&n)),
                    "loot_drop_scale" => gv.as_f64().is_some_and(|n| (0.0..=20.0).contains(&n)),
                    "camera_distance_scale" => gv.as_f64().is_some_and(|n| (0.25..=4.0).contains(&n)),
                    "camera_offset_x" | "camera_offset_y" => gv.as_f64().is_some_and(|n| (-3.0..=3.0).contains(&n)),
                    "camera_offset_z" => gv.as_f64().is_some_and(|n| (-5.0..=5.0).contains(&n)),
                    "camera_yaw_speed" | "camera_pitch_speed" | "gamepad_sensitivity_x" | "gamepad_sensitivity_y" =>
                        gv.as_f64().is_some_and(|n| (0.1..=5.0).contains(&n)),
                    "camera_input_damping" => gv.as_f64().is_some_and(|n| (0.0..=1.0).contains(&n)),
                    "camera_pivot_smoothing" => gv.as_f64().is_some_and(|n| (0.0..=100.0).contains(&n)),
                    "camera_sway_scale" => gv.as_f64().is_some_and(|n| (0.0..=3.0).contains(&n)),
                    "camera_pitch_zoom" | "camera_shake" | "hud_letterbox"
                    | "blood_player_only" | "blood_npc_only" | "blood_decal_all_surfaces"
                    | "blood_crisp_decals"
                    | "physics_destruction_persistent"
                    | "physics_destruction_easy_shatter"
                    | "physics_npc_collision" | "physics_ragdoll_instant_free_fall"
                    | "physics_ragdoll_never_freeze" | "physics_ragdoll_unclamp_speed"
                    | "free_cam" | "free_fly" => gv.is_boolean(),
                    "camera_fov" => gv.as_f64().is_some_and(|n| (30.0..=140.0).contains(&n)),
                    "camera_roll" => gv.as_f64().is_some_and(|n| (-180.0..=180.0).contains(&n)),
                    "free_cam_speed" => gv.as_f64().is_some_and(|n| (1.0..=200.0).contains(&n)),
                    "map_zoom_scale" => gv.as_f64().is_some_and(|n| (0.2..=4.0).contains(&n)),
                    "time_scale" => gv.as_f64().is_some_and(|n| (0.1..=3.0).contains(&n)),
                    "gamepad_inner_deadzone" => gv.as_f64().is_some_and(|n| (0.0..=0.6).contains(&n)),
                    "gamepad_outer_deadzone" => gv.as_f64().is_some_and(|n| (0.0..=0.5).contains(&n)),
                    "gamepad_curve" => gv.as_f64().is_some_and(|n| (0.25..=4.0).contains(&n)),
                    "hud_letterbox_scale" => gv.as_f64().is_some_and(|n| (0.0..=4.0).contains(&n)),
                    "blood_decal_lifetime_scale" | "blood_splatter_lifetime_scale"
                    | "blood_wetness_duration_scale"
                    | "physics_destruction_lifetime_scale" | "physics_debris_fade_scale" =>
                        gv.as_f64().is_some_and(|n| (0.05..=100.0).contains(&n)),
                    "blood_decal_fade_scale" | "blood_droplet_count_scale" =>
                        gv.as_f64().is_some_and(|n| (0.05..=20.0).contains(&n)),
                    "blood_spray_velocity_scale" => gv.as_f64().is_some_and(|n| (0.0..=20.0).contains(&n)),
                    "blood_gravity_scale" | "physics_ragdoll_gravity_factor" =>
                        gv.as_f64().is_some_and(|n| (-5.0..=10.0).contains(&n)),
                    "blood_sim_speed_scale" => gv.as_f64().is_some_and(|n| (0.05..=10.0).contains(&n)),
                    "blood_opacity_scale" => gv.as_f64().is_some_and(|n| (0.0..=10.0).contains(&n)),
                    "blood_splatter_scale" | "blood_pool_scale" =>
                        gv.as_f64().is_some_and(|n| (0.05..=10.0).contains(&n)),
                    "blood_pool_lifetime_scale" => gv.as_f64().is_some_and(|n| (0.1..=30.0).contains(&n)),
                    "blood_max_body_decals" => gv.as_u64().is_some_and(|n| (6..=32).contains(&n)),
                    "blood_tint_r" | "blood_tint_g" | "blood_tint_b" =>
                        gv.as_f64().is_some_and(|n| (n - -1.0).abs() <= 1e-4 || (0.05..=2.0).contains(&n)),
                    "blood_body_wet_gloss" | "blood_body_slope_sharpness" =>
                        gv.as_f64().is_some_and(|n| (n - -1.0).abs() <= 1e-4 || (0.0..=1.0).contains(&n)),
                    "blood_body_stain_opacity" =>
                        gv.as_f64().is_some_and(|n| (n - -1.0).abs() <= 1e-4 || (0.2..=2.5).contains(&n)),
                    "blood_body_scale" => gv.as_f64().is_some_and(|n| (0.25..=3.0).contains(&n)),
                    "physics_destruction_distance_scale" => gv.as_f64().is_some_and(|n| (0.1..=20.0).contains(&n)),
                    "physics_destruction_max_pieces" => gv.as_u64().is_some_and(|n| (100..=10_000_000).contains(&n)),
                    "physics_destruction_full_physics" => gv.is_boolean(),
                    "physics_destruction_fragility" => gv.as_u64().is_some_and(|n| n <= 10),
                    "physics_destruction_contact_scale" => gv.as_f64().is_some_and(|n| (0.05..=20.0).contains(&n)),
                    "physics_destruction_scatter_scale" => gv.as_f64().is_some_and(|n| (0.0..=10.0).contains(&n)),
                    "physics_destruction_debris_gravity" => gv.as_f64().is_some_and(|n| (-5.0..=10.0).contains(&n)),
                    "physics_destruction_debris_lin_damp" | "physics_destruction_debris_ang_damp" =>
                        gv.as_f64().is_some_and(|n| (-1.0..=50.0).contains(&n)),
                    "physics_destruction_debris_mass" =>
                        gv.as_f64().is_some_and(|n| (n - -1.0).abs() <= 1e-4 || (0.5..=500.0).contains(&n)),
                    "physics_destruction_damage_scale" => gv.as_f64().is_some_and(|n| (0.1..=100.0).contains(&n)),
                    "physics_destruction_one_hit" | "physics_destruction_debris_no_cull"
                    | "physics_ragdoll_suppress_cam_lock" | "physics_ragdoll_suppress_atk_rot"
                    | "physics_ragdoll_corpse_piling" | "physics_ragdoll_debris_ragdolls"
                    | "physics_ragdoll_debris_npcs" | "physics_ragdoll_corpses_npcs" => gv.is_boolean(),
                    "physics_destruction_chain_scale" => gv.as_f64().is_some_and(|n| (0.1..=20.0).contains(&n)),
                    "physics_destruction_debris_restit" =>
                        gv.as_f64().is_some_and(|n| (n - -1.0).abs() <= 1e-4 || (0.0..=0.98).contains(&n)),
                    "physics_destruction_debris_friction" =>
                        gv.as_f64().is_some_and(|n| (n - -1.0).abs() <= 1e-4 || (0.0..=4.0).contains(&n)),
                    "physics_destruction_debris_max_lin" | "physics_destruction_debris_max_ang" =>
                        gv.as_f64().is_some_and(|n| (n - -1.0).abs() <= 1e-4 || (1.0..=500.0).contains(&n)),
                    "physics_destruction_debris_density" =>
                        gv.as_f64().is_some_and(|n| (n - -1.0).abs() <= 1e-4 || (0.01..=100.0).contains(&n)),
                    "physics_destruction_unlock_disabled" =>
                        gv.as_u64().is_some_and(|n| n <= 2)
                            || gv.as_str().is_some_and(|s| matches!(s, "off" | "safe_world_props" | "all_fractured_sandbox")),
                    "physics_air_density" =>
                        gv.as_f64().is_some_and(|n| (n - -1.0).abs() <= 1e-4 || (0.0..=20.0).contains(&n)),
                    "physics_world_gravity_scale" => gv.as_f64().is_some_and(|n| (0.0..=5.0).contains(&n)),
                    "physics_ragdoll_impulse_scale" | "physics_ragdoll_horizontal_scale" =>
                        gv.as_f64().is_some_and(|n| (0.0..=10.0).contains(&n)),
                    "physics_ragdoll_death_launch_scale" => gv.as_f64().is_some_and(|n| (0.0..=50.0).contains(&n)),
                    "physics_ragdoll_linear_damping" | "physics_ragdoll_angular_damping" =>
                        gv.as_f64().is_some_and(|n| (-1.0..=50.0).contains(&n)),
                    "physics_ragdoll_upward_lift" => gv.as_f64().is_some_and(|n| (-20.0..=25.0).contains(&n)),
                    "physics_ragdoll_velocity_scale"
                    | "physics_ragdoll_motor_tau" | "physics_ragdoll_motor_damping"
                    | "physics_ragdoll_motor_max_force" | "physics_ragdoll_hierarchy_gain" =>
                        gv.as_f64().is_some_and(|n| (0.0..=5.0).contains(&n)),
                    "physics_ragdoll_transition_scale" => gv.as_f64().is_some_and(|n| (0.1..=5.0).contains(&n)),
                    "physics_ragdoll_motor_stiffness" | "physics_ragdoll_hit_react_dur"
                    | "physics_ragdoll_cancel_window" =>
                        gv.as_f64().is_some_and(|n| (0.0..=1.0).contains(&n)),
                    "physics_ragdoll_hit_pushback" | "physics_ragdoll_player_hitstop"
                    | "physics_ragdoll_npc_hitstop" =>
                        gv.as_f64().is_some_and(|n| (0.0..=2.0).contains(&n)),
                    "physics_ragdoll_disable_finishers" =>
                        gv.as_u64().is_some_and(|n| n <= 2)
                            || gv.as_str().is_some_and(|s| matches!(s, "off" | "fatal_groggy" | "lethal_assassination")),
                    "physics_ragdoll_finisher_hp_thresh" => gv.as_f64().is_some_and(|n| (0.0..=0.5).contains(&n)),
                    "physics_ragdoll_player_atk_speed" => gv.as_f64().is_some_and(|n| (0.5..=3.0).contains(&n)),
                    "physics_ragdoll_player_rec_speed" => gv.as_f64().is_some_and(|n| (1.0..=3.0).contains(&n)),
                    "physics_ragdoll_npc_react_speed" => gv.as_f64().is_some_and(|n| (1.0..=4.0).contains(&n)),
                    "physics_ragdoll_impulse_mode" =>
                        gv.as_u64().is_some_and(|n| n <= 2)
                            || gv.as_str().is_some_and(|s| matches!(s, "directional" | "limb_whip" | "spinless")),
                    "physics_ragdoll_dir_falloff" | "physics_ragdoll_point_falloff" =>
                        gv.as_f64().is_some_and(|n| (n - -1.0).abs() <= 1e-4 || (0.0..=1.0).contains(&n)),
                    "physics_ragdoll_bowling_thresh" => gv.as_f64().is_some_and(|n| (0.0..=30.0).contains(&n)),
                    "physics_corpse_lifetime_sec" => gv.as_f64().is_some_and(|n| (1.0..=3600.0).contains(&n)),
                    "physics_max_dead_bodies" => gv.as_u64().is_some_and(|n| (5..=500).contains(&n)),
                    _ => false,
                };
                if !valid {
                    warnings.push(format!("[Warn] tweaks.json: gameplay key {gk:?} has unsupported key or out-of-range value"));
                }
            }
        } else {
            warnings.push("[Warn] tweaks.json: 'gameplay' must be an object".into());
        }
    }
    if let Some(cam) = obj.get("camera") {
        if let Some(map) = cam.as_object() {
            for (ck, cv) in map {
                if ck == "note" { continue; }
                let valid = match ck.as_str() {
                    "distance_scale" => cv.as_f64().is_some_and(|n| (0.25..=4.0).contains(&n)),
                    "offset_x" | "offset_y" => cv.as_f64().is_some_and(|n| (-3.0..=3.0).contains(&n)),
                    "offset_z" => cv.as_f64().is_some_and(|n| (-5.0..=5.0).contains(&n)),
                    "yaw_speed" | "pitch_speed" | "turn_speed" => cv.as_f64().is_some_and(|n| (0.1..=5.0).contains(&n)),
                    "input_damping" => cv.as_f64().is_some_and(|n| (0.0..=1.0).contains(&n)),
                    "pivot_smoothing" => cv.as_f64().is_some_and(|n| (0.0..=100.0).contains(&n)),
                    "sway_scale" => cv.as_f64().is_some_and(|n| (0.0..=3.0).contains(&n)),
                    "pitch_zoom" | "camera_shake" => cv.is_boolean(),
                    "fov" => cv.as_f64().is_some_and(|n| (30.0..=140.0).contains(&n)),
                    "roll" => cv.as_f64().is_some_and(|n| (-180.0..=180.0).contains(&n)),
                    _ => false,
                };
                if !valid {
                    warnings.push(format!("[Warn] tweaks.json: camera key {ck:?} has unsupported key or out-of-range value"));
                }
            }
        } else {
            warnings.push("[Warn] tweaks.json: 'camera' must be an object".into());
        }
    }
    if let Some(pad) = obj.get("gamepad") {
        if let Some(map) = pad.as_object() {
            for (pk, pv) in map {
                if pk == "note" { continue; }
                let valid = match pk.as_str() {
                    "sensitivity" | "sensitivity_x" | "sensitivity_y" => pv.as_f64().is_some_and(|n| (0.1..=5.0).contains(&n)),
                    "inner_deadzone" => pv.as_f64().is_some_and(|n| (0.0..=0.6).contains(&n)),
                    "outer_deadzone" => pv.as_f64().is_some_and(|n| (0.0..=0.5).contains(&n)),
                    "curve" => pv.as_f64().is_some_and(|n| (0.25..=4.0).contains(&n)),
                    _ => false,
                };
                if !valid {
                    warnings.push(format!("[Warn] tweaks.json: gamepad key {pk:?} has unsupported key or out-of-range value"));
                }
            }
        } else {
            warnings.push("[Warn] tweaks.json: 'gamepad' must be an object".into());
        }
    }
    if let Some(hud) = obj.get("hud") {
        if let Some(map) = hud.as_object() {
            for (hk, hv) in map {
                if hk == "note" { continue; }
                let valid = match hk.as_str() {
                    "letterbox" => hv.is_boolean(),
                    "letterbox_scale" => hv.as_f64().is_some_and(|n| (0.0..=4.0).contains(&n)),
                    "hide_elements" | "show_elements" => hv
                        .as_array()
                        .is_some_and(|arr| arr.iter().all(|v| v.as_str().is_some_and(|s| !s.trim().is_empty()))),
                    _ => false,
                };
                if !valid {
                    warnings.push(format!("[Warn] tweaks.json: hud key {hk:?} has unsupported key or out-of-range value"));
                }
            }
        } else {
            warnings.push("[Warn] tweaks.json: 'hud' must be an object".into());
        }
    }
    if let Some(blood) = obj.get("blood") {
        if let Some(map) = blood.as_object() {
            for (bk, bv) in map {
                if bk == "note" { continue; }
                let valid = match bk.as_str() {
                    "decal_lifetime_scale" | "splatter_lifetime_scale" | "wetness_duration_scale" => bv.as_f64().is_some_and(|n| (0.05..=100.0).contains(&n)),
                    "decal_fade_scale" | "droplet_count_scale" => bv.as_f64().is_some_and(|n| (0.05..=20.0).contains(&n)),
                    "spray_velocity_scale" => bv.as_f64().is_some_and(|n| (0.0..=20.0).contains(&n)),
                    "gravity_scale" => bv.as_f64().is_some_and(|n| (-5.0..=10.0).contains(&n)),
                    "sim_speed_scale" => bv.as_f64().is_some_and(|n| (0.05..=10.0).contains(&n)),
                    "opacity_scale" => bv.as_f64().is_some_and(|n| (0.0..=10.0).contains(&n)),
                    "splatter_scale" | "pool_scale" => bv.as_f64().is_some_and(|n| (0.05..=10.0).contains(&n)),
                    "pool_lifetime_scale" | "pool_lifetime" => bv.as_f64().is_some_and(|n| (0.1..=30.0).contains(&n)),
                    "max_body_decals" => bv.as_u64().is_some_and(|n| (6..=32).contains(&n)),
                    "multi_hit_blood_count" => bv.as_u64().is_some_and(|n| (1..=5).contains(&n)),
                    "max_spawned_blood_pools" => bv.as_u64().is_some_and(|n| (32..=256).contains(&n)),
                    "spawned_blood_scale" => bv.as_f64().is_some_and(|n| (0.15..=2.5).contains(&n)),
                    "weapon_blood_lifetime_scale" => bv.as_f64().is_some_and(|n| (0.5..=10.0).contains(&n)),
                    "weapon_blood_opacity_scale" => bv.as_f64().is_some_and(|n| (0.5..=3.0).contains(&n)),
                    "player_spatter_intensity" => bv.as_f64().is_some_and(|n| (0.2..=3.0).contains(&n)),
                    "player_blood_duration_sec" => bv.as_f64().is_some_and(|n| (15.0..=300.0).contains(&n)),
                    "player_only" | "npc_only" | "decal_all_surfaces" | "crisp_blood_decals"
                    | "unlimited_blood_pools" | "player_attacker_spatter" | "spawn_hit_blood_pools"
                    | "corpse_bleed_pools" | "arterial_spray_bursts" | "bloody_footprints" => bv.is_boolean(),
                    "blood_tint_r" | "blood_tint_g" | "blood_tint_b" =>
                        bv.as_f64().is_some_and(|n| (n - -1.0).abs() <= 1e-4 || (0.05..=2.0).contains(&n)),
                    "body_wet_gloss" | "body_slope_sharpness" =>
                        bv.as_f64().is_some_and(|n| (n - -1.0).abs() <= 1e-4 || (0.0..=1.0).contains(&n)),
                    "body_stain_opacity" =>
                        bv.as_f64().is_some_and(|n| (n - -1.0).abs() <= 1e-4 || (0.2..=2.5).contains(&n)),
                    "body_blood_scale" => bv.as_f64().is_some_and(|n| (0.25..=3.0).contains(&n)),
                    _ => false,
                };
                if !valid {
                    warnings.push(format!("[Warn] tweaks.json: blood key {bk:?} has unsupported key or out-of-range value"));
                }
            }
        } else {
            warnings.push("[Warn] tweaks.json: 'blood' must be an object".into());
        }
    }
    if let Some(phys) = obj.get("physics") {
        if let Some(map) = phys.as_object() {
            for (pk, pv) in map {
                if pk == "note" { continue; }
                if pk == "ragdoll" {
                    if let Some(rmap) = pv.as_object() {
                        for (rk, rv) in rmap {
                            if rk == "note" { continue; }
                            let rvalid = match rk.as_str() {
                                "impulse_scale" | "horizontal_scale" => rv.as_f64().is_some_and(|n| (0.0..=10.0).contains(&n)),
                                "upward_lift" => rv.as_f64().is_some_and(|n| (-20.0..=25.0).contains(&n)),
                                "velocity_scale" | "motor_tau_scale" | "motor_damping_scale"
                                | "motor_max_force_scale" | "hierarchy_gain_scale" =>
                                    rv.as_f64().is_some_and(|n| (0.0..=5.0).contains(&n)),
                                "transition_scale" => rv.as_f64().is_some_and(|n| (0.1..=5.0).contains(&n)),
                                "corpse_lifetime_sec" => rv.as_f64().is_some_and(|n| (1.0..=3600.0).contains(&n)),
                                "max_dead_bodies" => rv.as_u64().is_some_and(|n| (5..=500).contains(&n)),
                                "instant_free_fall" | "never_freeze" | "unclamp_speed"
                                | "frame0_death_ragdoll" | "no_kill_animations" | "bypass_fatal_bleedout"
                                | "hit_flinch_enabled" | "heavy_hit_trips" | "sprint_bump_trips"
                                | "suppress_combat_camera_lock" | "suppress_forced_attack_rotation"
                                | "corpse_piling" | "debris_hits_ragdolls" | "debris_hits_npcs"
                                | "corpses_hit_npcs" => rv.is_boolean(),
                                "motor_stiffness" | "hit_flinch_stiffness" | "heavy_hit_chance"
                                | "hit_reaction_duration_scale" | "attack_cancel_window_scale" =>
                                    rv.as_f64().is_some_and(|n| (0.0..=1.0).contains(&n)),
                                "death_launch_scale" => rv.as_f64().is_some_and(|n| (0.0..=50.0).contains(&n)),
                                "gravity_factor" => rv.as_f64().is_some_and(|n| (-5.0..=10.0).contains(&n)),
                                "linear_damping" | "angular_damping" => rv.as_f64().is_some_and(|n| (-1.0..=50.0).contains(&n)),
                                "suppress_kill_slowmo" | "suppress_finisher_camera" =>
                                    rv.as_u64().is_some_and(|n| n <= 2)
                                        || rv.as_str().is_some_and(|s| matches!(s, "off" | "kills_only" | "all_combat")),
                                "reduce_hit_reactions" =>
                                    rv.as_u64().is_some_and(|n| n <= 3)
                                        || rv.as_str().is_some_and(|s| matches!(s, "off" | "reduce_pushback" | "suppress_all" | "full_strip" | "full_server_and_anim_strip")),
                                "disable_finisher_grabs" =>
                                    rv.as_u64().is_some_and(|n| n <= 2)
                                        || rv.as_str().is_some_and(|s| matches!(s, "off" | "fatal_groggy" | "lethal_assassination")),
                                "finisher_hp_threshold" => rv.as_f64().is_some_and(|n| (0.0..=0.5).contains(&n)),
                                "hit_pushback_scale" | "player_hitstop_scale" | "npc_hitstop_scale" =>
                                    rv.as_f64().is_some_and(|n| (0.0..=2.0).contains(&n)),
                                "player_attack_anim_speed" => rv.as_f64().is_some_and(|n| (0.5..=3.0).contains(&n)),
                                "player_recovery_speed" => rv.as_f64().is_some_and(|n| (1.0..=3.0).contains(&n)),
                                "npc_hit_reaction_speed" => rv.as_f64().is_some_and(|n| (1.0..=4.0).contains(&n)),
                                "impulse_mode" =>
                                    rv.as_u64().is_some_and(|n| n <= 2)
                                        || rv.as_str().is_some_and(|s| matches!(s, "directional" | "limb_whip" | "spinless")),
                                "directional_falloff" | "point_falloff" =>
                                    rv.as_f64().is_some_and(|n| (n - -1.0).abs() <= 1e-4 || (0.0..=1.0).contains(&n)),
                                "bowling_trip_threshold" | "heavy_hit_impulse" | "sprint_bump_impulse" =>
                                    rv.as_f64().is_some_and(|n| (0.0..=30.0).contains(&n)),
                                "hit_flinch_preset" => rv.as_u64().is_some_and(|n| n <= 16) || rv.is_string(),
                                "hit_flinch_duration" => rv.as_f64().is_some_and(|n| (0.05..=3.0).contains(&n)),
                                "hit_flinch_impulse" => rv.as_f64().is_some_and(|n| (0.0..=25.0).contains(&n)),
                                "hit_flinch_cooldown" => rv.as_f64().is_some_and(|n| (0.05..=10.0).contains(&n)),
                                "heavy_hit_min_damage" => rv.as_f64().is_some_and(|n| (1.0..=100000.0).contains(&n)),
                                "heavy_hit_cooldown" | "sprint_bump_cooldown" => rv.as_f64().is_some_and(|n| (0.2..=30.0).contains(&n)),
                                "sprint_bump_target" =>
                                    rv.as_u64().is_some_and(|n| n <= 1)
                                        || rv.as_str().is_some_and(|s| matches!(s, "enemies_only" | "all_npcs")),
                                "sprint_bump_min_speed" => rv.as_f64().is_some_and(|n| (1.0..=30.0).contains(&n)),
                                _ => false,
                            };
                            if !rvalid {
                                warnings.push(format!("[Warn] tweaks.json: physics.ragdoll key {rk:?} has unsupported key or out-of-range value"));
                            }
                        }
                    } else {
                        warnings.push("[Warn] tweaks.json: 'physics.ragdoll' must be an object".into());
                    }
                    continue;
                }
                let valid = match pk.as_str() {
                    "destruction_lifetime_scale" | "debris_fade_scale" => pv.as_f64().is_some_and(|n| (0.05..=100.0).contains(&n)),
                    "destruction_distance_scale" => pv.as_f64().is_some_and(|n| (0.1..=20.0).contains(&n)),
                    "destruction_max_pieces" => pv.as_u64().is_some_and(|n| (100..=10_000_000).contains(&n)),
                    "destruction_fragility" => pv.as_u64().is_some_and(|n| n <= 10),
                    "destruction_contact_break_scale" => pv.as_f64().is_some_and(|n| (0.05..=20.0).contains(&n)),
                    "destruction_debris_scatter_scale" => pv.as_f64().is_some_and(|n| (0.0..=10.0).contains(&n)),
                    "destruction_debris_gravity_factor" => pv.as_f64().is_some_and(|n| (-5.0..=10.0).contains(&n)),
                    "destruction_debris_linear_damping" | "destruction_debris_angular_damping" =>
                        pv.as_f64().is_some_and(|n| (-1.0..=50.0).contains(&n)),
                    "destruction_debris_mass" =>
                        pv.as_f64().is_some_and(|n| (n - -1.0).abs() <= 1e-4 || (0.5..=500.0).contains(&n)),
                    "destruction_damage_scale" => pv.as_f64().is_some_and(|n| (0.1..=100.0).contains(&n)),
                    "destruction_chain_reaction_scale" => pv.as_f64().is_some_and(|n| (0.1..=20.0).contains(&n)),
                    "destruction_debris_restitution" =>
                        pv.as_f64().is_some_and(|n| (n - -1.0).abs() <= 1e-4 || (0.0..=0.98).contains(&n)),
                    "destruction_debris_friction" =>
                        pv.as_f64().is_some_and(|n| (n - -1.0).abs() <= 1e-4 || (0.0..=4.0).contains(&n)),
                    "destruction_debris_max_linear_speed" | "destruction_debris_max_angular_speed" =>
                        pv.as_f64().is_some_and(|n| (n - -1.0).abs() <= 1e-4 || (1.0..=500.0).contains(&n)),
                    "destruction_debris_density" =>
                        pv.as_f64().is_some_and(|n| (n - -1.0).abs() <= 1e-4 || (0.01..=100.0).contains(&n)),
                    "destruction_unlock_disabled" | "unlock_disabled_destructibles" =>
                        pv.as_u64().is_some_and(|n| n <= 2)
                            || pv.as_str().is_some_and(|s| matches!(s, "off" | "safe_world_props" | "all_fractured_sandbox")),
                    "air_density" =>
                        pv.as_f64().is_some_and(|n| (n - -1.0).abs() <= 1e-4 || (0.0..=20.0).contains(&n)),
                    "world_gravity_scale" => pv.as_f64().is_some_and(|n| (0.0..=5.0).contains(&n)),
                    "destruction_persistent" | "destruction_full_physics_debris" | "destruction_easy_shatter"
                    | "destruction_one_hit_destroy" | "destruction_debris_no_cull"
                    | "npc_collision" | "ragdoll_instant_free_fall" | "ragdoll_never_freeze" | "ragdoll_unclamp_speed" => pv.is_boolean(),
                    "ragdoll_impulse_scale" | "ragdoll_horizontal_scale" => pv.as_f64().is_some_and(|n| (0.0..=10.0).contains(&n)),
                    "ragdoll_death_launch_scale" => pv.as_f64().is_some_and(|n| (0.0..=50.0).contains(&n)),
                    "ragdoll_gravity_factor" => pv.as_f64().is_some_and(|n| (-5.0..=10.0).contains(&n)),
                    "ragdoll_linear_damping" | "ragdoll_angular_damping" => pv.as_f64().is_some_and(|n| (-1.0..=50.0).contains(&n)),
                    "ragdoll_upward_lift" => pv.as_f64().is_some_and(|n| (-20.0..=25.0).contains(&n)),
                    "ragdoll_velocity_scale" => pv.as_f64().is_some_and(|n| (0.0..=5.0).contains(&n)),
                    "ragdoll_transition_scale" => pv.as_f64().is_some_and(|n| (0.1..=5.0).contains(&n)),
                    "ragdoll_motor_stiffness" => pv.as_f64().is_some_and(|n| (0.0..=1.0).contains(&n)),
                    "corpse_lifetime_sec" => pv.as_f64().is_some_and(|n| (1.0..=3600.0).contains(&n)),
                    "max_dead_bodies" => pv.as_u64().is_some_and(|n| (5..=500).contains(&n)),
                    _ => false,
                };
                if !valid {
                    warnings.push(format!("[Warn] tweaks.json: physics key {pk:?} has unsupported key or out-of-range value"));
                }
            }
        } else {
            warnings.push("[Warn] tweaks.json: 'physics' must be an object".into());
        }
    }
    if let Some(hooks) = obj.get("hooks") {
        if let Some(arr) = hooks.as_array() {
            if arr.len() > 32 {
                warnings.push("[Warn] tweaks.json: 'hooks' exceeds 32 entries".into());
            }
            for (idx, h) in arr.iter().enumerate() {
                let Some(hobj) = h.as_object() else {
                    warnings.push(format!("[Warn] tweaks.json: hooks[{idx}] must be an object"));
                    continue;
                };
                let ch = hobj.get("channel").and_then(|x| x.as_str()).unwrap_or("");
                if !matches!(
                    ch,
                    "on_damage" | "on_stamina_cost" | "on_mp_cost" | "on_shop_price" | "on_craft_cost"
                    | "on_gather_mult" | "on_parry_window" | "on_move_speed" | "on_jump_scale"
                    | "on_skill_xp" | "on_durability_wear" | "on_item_cooldown" | "on_loot_drop"
                    | "on_catch_quantity" | "on_trap_chance" | "on_parry_range" | "on_wind"
                    | "on_conquest_gauge" | "on_boss_rush_limit" | "on_camera_distance"
                    | "on_camera_turn_speed" | "on_gamepad_sensitivity"
                    | "on_blood_decal_lifetime" | "on_blood_splatter_scale" | "on_destruction_lifetime"
                ) {
                    warnings.push(format!("[Warn] tweaks.json: hooks[{idx}] unknown channel {ch:?}"));
                }
                for (fk, fv) in hobj {
                    if fk == "channel" || fk == "note" { continue; }
                    let valid = match fk.as_str() {
                        "target" => ch == "on_damage" && fv.as_str().is_some_and(|s| s == "dealt" || s == "taken"),
                        "priority" => fv.as_i64().is_some_and(|n| (-1000..=1000).contains(&n)),
                        "mult" => fv.as_f64().is_some_and(|n| (0.0..=100.0).contains(&n)),
                        "add" => fv.as_f64().is_some_and(|n| (-1000.0..=1000.0).contains(&n)),
                        "enabled" => fv.is_boolean(),
                        _ => false,
                    };
                    if !valid {
                        warnings.push(format!("[Warn] tweaks.json: hooks[{idx}] invalid field {fk:?}"));
                    }
                }
            }
        } else {
            warnings.push("[Warn] tweaks.json: 'hooks' must be an array".into());
        }
    }
}

pub fn export_mod_zip(cat: &Catalog, source_dir: &Path, out_zip: &Path) -> Result<ExportOutcome> {
    export_mod_zip_with_layout(cat, source_dir, out_zip, ExportLayout::Bin64Root)
}

pub fn export_mod_zip_with_layout(
    cat: &Catalog,
    source_dir: &Path,
    out_zip: &Path,
    layout: ExportLayout,
) -> Result<ExportOutcome> {
    if !source_dir.join("script.json").is_file() {
        return Err(Error::new("source folder has no script.json"));
    }
    let id = source_dir
        .file_name()
        .and_then(|s| s.to_str())
        .unwrap_or("")
        .trim()
        .to_string();
    if !valid_script_id(&id) {
        return Err(Error::new(format!(
            "script folder name {id:?} must use 1..64 ASCII letters, digits, _ or -"
        )));
    }
    let (name, version, lua_api, changes, native) = manifest_summary(source_dir, &id)
        .ok_or_else(|| Error::new("script.json is missing required name/version fields"))?;
    let report = check::run(cat, source_dir)?;
    let mut warnings: Vec<String> = report
        .items
        .iter()
        .filter(|i| matches!(i.state, State::Fail | State::Warn))
        .map(|i| format!("[{:?}] {}: {}", i.state, i.title, i.detail))
        .collect();
    validate_tweaks_file(source_dir, &mut warnings);

    let mut author = String::new();
    let mut requires: Vec<String> = Vec::new();
    let mut uses_ui = false;
    if let Ok(sj_raw) = fs::read_to_string(source_dir.join("script.json")) {
        if let Ok(sj) = serde_json::from_str::<Value>(&sj_raw) {
            if let Some(a) = sj.get("author").and_then(|x| x.as_str()) {
                author = a.trim().to_string();
            }
            if let Some(uarr) = sj.get("uses").and_then(|x| x.as_array()) {
                uses_ui = uarr.iter().any(|u| u.as_str() == Some("ui"));
            }
            if let Some(arr) = sj.get("requires").and_then(|x| x.as_array()) {
                for dep in arr {
                    if let Some(ds) = dep.as_str() {
                        if !version_rules::parse(ds).is_some_and(|rule| valid_script_id(&rule.name)) {
                            warnings.push(format!("[Warn] script.json requires: invalid mod id {ds:?}"));
                        } else {
                            requires.push(ds.to_string());
                        }
                    }
                }
            }
        }
    }

    let root_prefix = match layout {
        ExportLayout::Bin64Root => format!("bin64/BSX/scripts/{id}"),
        ExportLayout::BsxScripts => format!("BSX/scripts/{id}"),
    };
    let layout_str = match layout {
        ExportLayout::Bin64Root => "bin64_root".to_string(),
        ExportLayout::BsxScripts => "bsx_scripts".to_string(),
    };

    let mut rels = Vec::new();
    collect_files_with_bundled_data(source_dir, &mut rels)?;
    let mut entries: Vec<(String, Vec<u8>)> = Vec::new();
    let mut has_install_doc = false;
    for rel in rels {
        let lower = rel.to_ascii_lowercase();
        if lower.ends_with(".zip") || lower.ends_with(".tmp") {
            continue;
        }
        if lower == "install.txt" {
            has_install_doc = true;
        }
        let bytes = fs::read(source_dir.join(&rel))?;
        if lower.ends_with(".lua") {
            let txt = String::from_utf8_lossy(&bytes);
            if txt.contains("bsx.ui") || txt.contains("bsx.draw") {
                uses_ui = true;
            }
        }
        entries.push((format!("{root_prefix}/{rel}"), bytes));
    }

    let caps_desc = match (changes, native) {
        (_, true) => "Native + Changes (manual approval in BSX.Lua.dll.ini)",
        (true, false) => "Changes (1-click approval & enable in BSX Overlay or CDAL Studio)",
        (false, false) => "Read-only / Safe tier (no extra INI approval needed)",
    };

    if !has_install_doc {
        let mut txt = format!(
            "{name} v{version} (BSX Lua API {lua_api})\n==========================================\n\n"
        );
        txt.push_str(&format!("{}\n\n", report.mod_page_line));
        txt.push_str("Install (Vortex / MO2 or manual):\n");
        if matches!(layout, ExportLayout::Bin64Root) {
            txt.push_str("1. Install CDAL and BSX into Crimson Desert\\bin64.\n");
            txt.push_str("2. Install this archive via Vortex / MO2 (set game root if asked so bin64\\ aligns with Crimson Desert\\bin64), or extract bin64\\ into your game folder.\n");
        } else {
            txt.push_str("1. Install CDAL and BSX into Crimson Desert\\bin64.\n");
            txt.push_str(&format!("2. Copy BSX\\scripts\\{id} into Crimson Desert\\bin64\\BSX\\scripts\\{id}.\n"));
        }
        if !requires.is_empty() {
            txt.push_str(&format!("Required script dependencies: {}\n", requires.join(", ")));
        }
        if uses_ui {
            txt.push_str("UI / Overlay: set [Overlay] Enabled=1 in BSX\\plugins\\BSX.Overlay.dll.ini (or enable Overlay in CDAL Studio -> Set up).\n");
        }
        if changes && !native {
            txt.push_str("3. Launch the game and press F10 to open BSX Overlay -> click 'Approve & Enable' (or use CDAL Studio Deploy & Approve).\n");
        } else if native {
            txt.push_str(&format!("3. Native tier: approve {id} manually in BSX\\plugins\\BSX.Lua.dll.ini ([Native] / [Native.SHA256]).\n"));
        }
        entries.push((format!("{root_prefix}/INSTALL.txt"), txt.into_bytes()));
    }

    let reqs_line = if requires.is_empty() {
        String::new()
    } else {
        format!("\n- Required BSX scripts: `{}`", requires.join("`, `"))
    };
    let reqs_bb = if requires.is_empty() {
        String::new()
    } else {
        format!("\n[*] Required BSX scripts: [b]{}[/b]", requires.join(", "))
    };
    let overlay_line = if uses_ui {
        "\n- **BSX Overlay**: make sure `[Overlay] Enabled=1` is enabled in `BSX\\plugins\\BSX.Overlay.dll.ini`"
    } else {
        ""
    };
    let overlay_bb = if uses_ui {
        "\n[*] [b]BSX Overlay[/b]: ensure [code][Overlay] Enabled=1[/code] in [code]BSX\\plugins\\BSX.Overlay.dll.ini[/code]"
    } else {
        ""
    };
    let author_line = if author.is_empty() { String::new() } else { format!(" by {author}") };

    let nexus_bbcode = format!(
        "[size=4][b]{name} v{version}[/b]{author_line}[/size]\n\n\
         [b]Requirements[/b]\n\
         [list]\n\
         [*] {req}\n\
         [*] [b]BSX Lua API {lua_api}[/b]: {caps}{overlay_bb}{reqs_bb}\n\
         [/list]\n\n\
         [b]Installation[/b]\n\
         [list=1]\n\
         [*] Install CDAL + BSX into [code]Crimson Desert\\bin64[/code].\n\
         [*] Install this archive with Vortex/MO2 or extract it so files land in [code]Crimson Desert\\bin64\\BSX\\scripts\\{id}[/code].\n\
         {step3}\
         [/list]",
        req = report.mod_page_line,
        caps = caps_desc,
        step3 = if changes && !native {
            "[*] Launch the game, open BSX Overlay ([code]F10[/code]), and click [b]Approve & Enable[/b].\n"
        } else if native {
            "[*] Native script: add SHA-256 approval under [code][Native][/code] in [code]BSX\\plugins\\BSX.Lua.dll.ini[/code].\n"
        } else {
            ""
        }
    );

    let nexus_markdown = format!(
        "## {name} v{version}{author_line}\n\n\
         ### Requirements\n\
         - {req}\n\
         - **BSX Lua API {lua_api}**: {caps}{overlay_line}{reqs_line}\n\n\
         ### Installation\n\
         1. Install CDAL + BSX into `Crimson Desert\\bin64`.\n\
         2. Install this archive with Vortex/MO2 or extract it so files land in `Crimson Desert\\bin64\\BSX\\scripts\\{id}`.\n\
         {step3}",
        req = report.mod_page_line,
        caps = caps_desc,
        step3 = if changes && !native {
            "3. Launch the game, open BSX Overlay (`F10`), and click **Approve & Enable**.\n"
        } else if native {
            "3. Native script: add SHA-256 approval under `[Native]` in `BSX\\plugins\\BSX.Lua.dll.ini`.\n"
        } else {
            ""
        }
    );

    let enroll_command = format!(
        "cdal-studio enroll \"{}\" --name \"{}\" --author \"{}\"",
        source_dir.display(),
        name.replace('"', ""),
        if author.is_empty() { "YourHandle".into() } else { author.replace('"', "") }
    );

    let packed = entries.len();
    let bytes = write_zip_bundle(out_zip, &entries)?;
    Ok(ExportOutcome {
        zip_path: out_zip.display().to_string(),
        script_id: id,
        files_packed: packed,
        bytes,
        layout: layout_str,
        warnings,
        nexus_bbcode,
        nexus_markdown,
        enroll_command,
    })
}

pub fn find_types_lua(sdk: Option<&Path>) -> Option<PathBuf> {
    let mut candidates: Vec<PathBuf> = Vec::new();
    if let Some(s) = sdk {
        candidates.push(s.join("bsx").join("lua").join("types").join("bsx.lua"));
        candidates.push(s.join("lua").join("types").join("bsx.lua"));
    }
    if let Ok(exe) = std::env::current_exe() {
        if let Some(dir) = exe.parent() {
            candidates.push(dir.join("resources").join("bsx").join("lua").join("types").join("bsx.lua"));
            candidates.push(dir.join("bsx").join("lua").join("types").join("bsx.lua"));
            for anc in dir.ancestors().take(4) {
                candidates.push(anc.join("bsx").join("lua").join("types").join("bsx.lua"));
            }
        }
    }
    if let Ok(cwd) = std::env::current_dir() {
        for anc in cwd.ancestors().take(4) {
            candidates.push(anc.join("bsx").join("lua").join("types").join("bsx.lua"));
        }
    }
    #[cfg(debug_assertions)]
    {
        let repo_root = PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("../..");
        candidates.push(repo_root.join("bsx").join("lua").join("types").join("bsx.lua"));
    }
    candidates.into_iter().find(|p| p.is_file())
}

pub fn write_luarc_for_project(source_dir: &Path, sdk: Option<&Path>) -> Result<(PathBuf, Option<PathBuf>)> {
    if !source_dir.is_dir() {
        return Err(Error::new(format!("{} is not a folder", source_dir.display())));
    }
    let types_file = find_types_lua(sdk);
    let types_dir = types_file.as_ref().and_then(|p| p.parent().map(Path::to_path_buf));
    let luarc_path = source_dir.join(".luarc.json");
    let mut libs: Vec<String> = Vec::new();
    if let Some(ref td) = types_dir {
        libs.push(td.display().to_string());
    }
    let obj = serde_json::json!({
        "$schema": "https://raw.githubusercontent.com/LuaLS/vscode-lua/master/setting/schema.json",
        "runtime.version": "LuaJIT",
        "workspace.library": libs,
        "workspace.checkThirdParty": false,
        "diagnostics.globals": ["bsx", "game", "cdal", "config", "mem"],
    });
    let pretty = serde_json::to_string_pretty(&obj).map_err(|e| Error::new(e.to_string()))?;
    fs::write(&luarc_path, format!("{pretty}\n"))?;
    Ok((luarc_path, types_dir))
}

pub fn open_in_vscode(source_dir: &Path, sdk: Option<&Path>) -> Result<VscodeOutcome> {
    let (luarc_path, types_dir) = write_luarc_for_project(source_dir, sdk)?;
    let launched = {
        let mut cmd = match crate::workcopy::find_agent("code") {
            Some(exe) => Command::new(exe),
            None => Command::new("code"),
        };
        cmd.arg(source_dir);
        #[cfg(windows)]
        {
            use std::os::windows::process::CommandExt;
            cmd.creation_flags(0x0800_0000);
        }
        cmd.spawn().is_ok()
    };
    Ok(VscodeOutcome {
        luarc_path: luarc_path.display().to_string(),
        types_dir: types_dir.map(|p| p.display().to_string()),
        launched,
    })
}

fn read_u16_le(b: &[u8], off: usize) -> Result<u16> {
    b.get(off..off + 2)
        .map(|s| u16::from_le_bytes([s[0], s[1]]))
        .ok_or_else(|| Error::new("truncated ZIP integer"))
}

fn read_u32_le(b: &[u8], off: usize) -> Result<u32> {
    b.get(off..off + 4)
        .map(|s| u32::from_le_bytes([s[0], s[1], s[2], s[3]]))
        .ok_or_else(|| Error::new("truncated ZIP integer"))
}

fn sanitize_zip_parts(raw_name: &str) -> Result<Option<Vec<String>>> {
    if raw_name.ends_with('/') || raw_name.ends_with('\\') {
        return Ok(None);
    }
    let norm = raw_name.replace('\\', "/");
    if norm.starts_with('/') || norm.contains(':') {
        return Err(Error::new(format!("unsafe ZIP entry path {raw_name:?}")));
    }
    let mut parts = Vec::new();
    for seg in norm.split('/') {
        if seg.is_empty() || seg == "." {
            continue;
        }
        if seg == ".." || seg.contains('\0') {
            return Err(Error::new(format!("unsafe ZIP entry path {raw_name:?}")));
        }
        parts.push(seg.to_string());
    }
    if parts.is_empty() {
        Ok(None)
    } else {
        Ok(Some(parts))
    }
}

pub(crate) fn read_zip_entries(raw: &[u8]) -> Result<Vec<(Vec<String>, Vec<u8>)>> {
    read_zip_entries_matching(raw, |_| true)
}

pub(crate) fn read_zip_entries_matching(
    raw: &[u8],
    keep: impl Fn(&[String]) -> bool,
) -> Result<Vec<(Vec<String>, Vec<u8>)>> {
    use std::io::Read;
    const MAX_ENTRIES: usize = 1024;
    const MAX_TOTAL_BYTES: usize = 32 * 1024 * 1024;

    if raw.len() < 22 {
        return Err(Error::new("file is too small to be a valid ZIP archive"));
    }
    let search_start = raw.len().saturating_sub(65536 + 22);
    let eocd_off = (search_start..=raw.len() - 22)
        .rev()
        .find(|&i| raw[i..i + 4] == [0x50, 0x4B, 0x05, 0x06])
        .ok_or_else(|| Error::new("ZIP end-of-central-directory signature not found"))?;
    let total_entries = read_u16_le(raw, eocd_off + 10)? as usize;
    let cd_size = read_u32_le(raw, eocd_off + 12)? as usize;
    let cd_off = read_u32_le(raw, eocd_off + 16)? as usize;
    if total_entries > MAX_ENTRIES {
        return Err(Error::new("ZIP contains too many entries (> 1024)"));
    }
    if cd_off.checked_add(cd_size).is_none_or(|end| end > eocd_off) {
        return Err(Error::new("ZIP central directory extends past EOF"));
    }

    let mut pos = cd_off;
    let mut out = Vec::with_capacity(total_entries);
    let mut total_unpacked = 0usize;
    for _ in 0..total_entries {
        if pos + 46 > cd_off + cd_size || raw[pos..pos + 4] != [0x50, 0x4B, 0x01, 0x02] {
            return Err(Error::new("invalid ZIP central directory entry"));
        }
        let flags = read_u16_le(raw, pos + 8)?;
        if (flags & 1) != 0 {
            return Err(Error::new("encrypted ZIP entries are not supported"));
        }
        let method = read_u16_le(raw, pos + 10)?;
        let expected_crc = read_u32_le(raw, pos + 16)?;
        let comp_size = read_u32_le(raw, pos + 20)? as usize;
        let uncomp_size = read_u32_le(raw, pos + 24)? as usize;
        let name_len = read_u16_le(raw, pos + 28)? as usize;
        let extra_len = read_u16_le(raw, pos + 30)? as usize;
        let comment_len = read_u16_le(raw, pos + 32)? as usize;
        let local_off = read_u32_le(raw, pos + 42)? as usize;
        let name_end = pos + 46 + name_len;
        if name_end + extra_len + comment_len > cd_off + cd_size {
            return Err(Error::new("truncated ZIP central directory record"));
        }
        let name = String::from_utf8_lossy(&raw[pos + 46..name_end]).to_string();
        pos = name_end + extra_len + comment_len;

        let Some(parts) = sanitize_zip_parts(&name)? else {
            continue;
        };
        if !keep(&parts) {
            continue;
        }
        if uncomp_size > MAX_TOTAL_BYTES || total_unpacked + uncomp_size > MAX_TOTAL_BYTES {
            return Err(Error::new("ZIP extracted size exceeds 32 MiB limit"));
        }
        if local_off + 30 > cd_off || raw[local_off..local_off + 4] != [0x50, 0x4B, 0x03, 0x04] {
            return Err(Error::new(format!("invalid local file header for {name}")));
        }
        let lh_name_len = read_u16_le(raw, local_off + 26)? as usize;
        let lh_extra_len = read_u16_le(raw, local_off + 28)? as usize;
        let data_start = local_off + 30 + lh_name_len + lh_extra_len;
        let data_end = data_start
            .checked_add(comp_size)
            .ok_or_else(|| Error::new("ZIP size overflow"))?;
        if data_end > cd_off {
            return Err(Error::new(format!("truncated payload for {name}")));
        }
        let payload = &raw[data_start..data_end];
        let mut data = Vec::with_capacity(uncomp_size);
        match method {
            0 => data.extend_from_slice(payload),
            8 => {
                DeflateDecoder::new(payload)
                    .take((MAX_TOTAL_BYTES - total_unpacked + 1) as u64)
                    .read_to_end(&mut data)
                    .map_err(|e| Error::new(format!("failed to inflate {name}: {e}")))?;
            }
            m => return Err(Error::new(format!("unsupported ZIP compression method {m} for {name}"))),
        }
        let mut crc = Crc::new();
        crc.update(&data);
        if crc.sum() != expected_crc {
            return Err(Error::new(format!("CRC mismatch in ZIP entry {name}")));
        }
        total_unpacked += data.len();
        out.push((parts, data));
    }
    Ok(out)
}

pub fn import_mod_zip(zip_path: &Path, bin64: &Path) -> Result<ImportOutcome> {
    if !zip_path.is_file() {
        return Err(Error::new(format!("{} does not exist", zip_path.display())));
    }
    let raw = fs::read(zip_path)?;
    let entries = read_zip_entries(&raw)?;
    let manifest_pos = entries
        .iter()
        .filter(|(parts, _)| parts.last().is_some_and(|p| p.eq_ignore_ascii_case("script.json")))
        .min_by_key(|(parts, _)| parts.len())
        .map(|(parts, _)| parts[..parts.len() - 1].to_vec())
        .ok_or_else(|| Error::new("ZIP contains no BSX Lua script.json manifest"))?;

    let id = match manifest_pos.last() {
        Some(dir) => dir.clone(),
        None => {
            let stem = zip_path
                .file_stem()
                .and_then(|s| s.to_str())
                .unwrap_or("imported_mod");
            let s = slug(stem);
            if s.is_empty() { "imported_mod".into() } else { s }
        }
    };
    if !valid_script_id(&id) {
        return Err(Error::new(format!(
            "script folder name {id:?} inside ZIP must use 1..64 ASCII letters, digits, _ or -"
        )));
    }

    let prefix_len = manifest_pos.len();
    let mut staged: Vec<(PathBuf, Vec<u8>)> = Vec::new();
    for (parts, data) in entries {
        if parts.len() <= prefix_len || parts[..prefix_len] != manifest_pos[..] {
            continue;
        }
        let rel_parts = &parts[prefix_len..];
        let mut rel = PathBuf::new();
        for seg in rel_parts {
            rel.push(seg);
        }
        if let Some(ext) = rel.extension().and_then(|e| e.to_str()) {
            let lower = ext.to_ascii_lowercase();
            if matches!(lower.as_str(), "exe" | "dll" | "asi") {
                return Err(Error::new(format!(
                    "refusing executable file {} inside script ZIP",
                    rel.display()
                )));
            }
        }
        staged.push((rel, data));
    }
    if staged.is_empty() {
        return Err(Error::new("ZIP contained no files for the script"));
    }

    let bin64 = doctor::normalize_game_path(bin64);
    let target = bin64.join("BSX").join("scripts").join(&id);
    if is_symlink_or_junction(&target) {
        return Err(Error::new(format!(
            "{} is a symlink or junction; update or remove it in your mod manager instead",
            target.display()
        )));
    }
    let stage_tmp = bin64.join("BSX").join("scripts").join(format!(".import-{id}-{}", std::process::id()));
    let _ = fs::remove_dir_all(&stage_tmp);
    fs::create_dir_all(&stage_tmp)?;
    for (rel, data) in &staged {
        let out = stage_tmp.join(rel);
        if let Some(p) = out.parent() {
            fs::create_dir_all(p)?;
        }
        fs::write(&out, data)?;
    }
    let Some((_, _, _, changes, native)) = manifest_summary(&stage_tmp, &id) else {
        let _ = fs::remove_dir_all(&stage_tmp);
        return Err(Error::new("script.json inside ZIP is missing required name/version fields"));
    };

    commit_staged_dir(&stage_tmp, &target)?;

    let needs_approval = changes || native;
    Ok(ImportOutcome {
        script_id: id,
        target_folder: target.display().to_string(),
        files_extracted: staged.len(),
        changes,
        native,
        needs_approval,
    })
}

struct StagedDropScript {
    script_id: String,
    name: String,
    version: String,
    author: Option<String>,
    lua_api: u32,
    changes: bool,
    native: bool,
    source_dir: Option<PathBuf>,
    files: Vec<(PathBuf, Vec<u8>)>,
}

pub(crate) fn is_symlink_or_junction(path: &Path) -> bool {
    fs::symlink_metadata(path).is_ok_and(|meta| is_link(&meta))
}

pub(crate) fn is_link(meta: &fs::Metadata) -> bool {
    if meta.file_type().is_symlink() {
        return true;
    }
    #[cfg(windows)]
    {
        use std::os::windows::fs::MetadataExt;
        // FILE_ATTRIBUTE_REPARSE_POINT (0x0400) catches NTFS junctions as well as symlinks.
        if (meta.file_attributes() & 0x0400) != 0 {
            return true;
        }
    }
    false
}

fn is_native_binary_ext(ext: &str) -> bool {
    matches!(
        ext.to_ascii_lowercase().as_str(),
        "exe" | "dll" | "asi" | "pak" | "sys" | "msi" | "scr" | "com"
    )
}

fn is_blocked_script_file_ext(ext: &str) -> bool {
    is_native_binary_ext(ext)
        || matches!(ext.to_ascii_lowercase().as_str(), "bat" | "cmd" | "ps1" | "vbs")
}

fn parse_manifest_bytes(
    bytes: &[u8],
    fallback_id: &str,
) -> Option<(String, String, Option<String>, u32, bool, bool)> {
    let slice = bytes.strip_prefix(&[0xEF, 0xBB, 0xBF]).unwrap_or(bytes);
    let text = std::str::from_utf8(slice).ok()?;
    let v: Value = serde_json::from_str(text).ok()?;
    let name = v.get("name")?.as_str()?.trim();
    let version = v.get("version")?.as_str()?.trim();
    if name.is_empty() || version.is_empty() {
        return None;
    }
    let author = v
        .get("author")
        .and_then(|a| a.as_str())
        .map(str::trim)
        .filter(|s| !s.is_empty())
        .map(ToString::to_string);
    let lua_api = v.get("lua_api").and_then(|n| n.as_u64()).unwrap_or(2) as u32;
    let changes = v.get("changes").and_then(|b| b.as_bool()).unwrap_or(false);
    let native = v.get("native").and_then(|b| b.as_bool()).unwrap_or(false);
    let resolved_name = if name.is_empty() { fallback_id } else { name };
    Some((resolved_name.to_string(), version.to_string(), author, lua_api, changes, native))
}

fn derive_drop_script_id(dir_name: Option<&str>, fallback_stem: &str, manifest_name: &str) -> String {
    if let Some(d) = dir_name {
        if valid_script_id(d) {
            return d.to_string();
        }
        let s = slug(d);
        if valid_script_id(&s) {
            return s;
        }
    }
    let from_stem = slug(fallback_stem);
    if valid_script_id(&from_stem) {
        return from_stem;
    }
    let from_name = slug(manifest_name);
    if valid_script_id(&from_name) {
        return from_name;
    }
    "imported_mod".to_string()
}

fn has_preserved_user_data(target: &Path) -> bool {
    if target.join("settings.ini").is_file() {
        return true;
    }
    let data_dir = target.join("data");
    if !data_dir.is_dir() || is_symlink_or_junction(&data_dir) {
        return false;
    }
    let mut files = Vec::new();
    if collect_files(target, &data_dir, &mut files, false).is_err() {
        return false;
    }
    files.iter().any(|rel| !is_bundled_data_rel(rel))
}

fn preserve_user_files(existing_target: &Path, stage_tmp: &Path) -> Result<bool> {
    let mut preserved = false;
    let existing_settings = existing_target.join("settings.ini");
    if existing_settings.is_file() && !is_symlink_or_junction(&existing_settings) {
        fs::copy(&existing_settings, stage_tmp.join("settings.ini"))?;
        preserved = true;
    }
    let data_dir = existing_target.join("data");
    if data_dir.is_dir() && !is_symlink_or_junction(&data_dir) {
        let mut rels = Vec::new();
        collect_files(existing_target, &data_dir, &mut rels, false)?;
        for rel in rels {
            let dst = stage_tmp.join(&rel);
            if dst.exists() {
                continue;
            }
            let src = existing_target.join(&rel);
            if let Some(parent) = dst.parent() {
                fs::create_dir_all(parent)?;
            }
            fs::copy(&src, &dst)?;
            preserved = true;
        }
    }
    Ok(preserved)
}

fn commit_staged_dir(stage_tmp: &Path, target: &Path) -> Result<(bool, bool)> {
    if is_symlink_or_junction(target) {
        let _ = fs::remove_dir_all(stage_tmp);
        return Err(Error::new(format!(
            "{} is a symlink or junction; update or remove it in your mod manager instead",
            target.display()
        )));
    }
    if let Some(parent) = target.parent() {
        fs::create_dir_all(parent)?;
    }
    if target.exists() {
        let preserved = match preserve_user_files(target, stage_tmp) {
            Ok(p) => p,
            Err(e) => {
                let _ = fs::remove_dir_all(stage_tmp);
                return Err(e);
            }
        };
        let parent = target.parent().unwrap_or_else(|| Path::new("."));
        let base_name = target
            .file_name()
            .and_then(|s| s.to_str())
            .unwrap_or("script");
        let backup_tmp = parent.join(format!(".backup-{base_name}-{}", std::process::id()));
        let _ = fs::remove_dir_all(&backup_tmp);
        if let Err(e) = fs::rename(target, &backup_tmp) {
            let _ = fs::remove_dir_all(stage_tmp);
            return Err(Error::new(format!(
                "could not replace {}: {e} (close the game or any editor using files in that folder and try again)",
                target.display()
            )));
        }
        if let Err(e) = fs::rename(stage_tmp, target) {
            let _ = fs::rename(&backup_tmp, target);
            let _ = fs::remove_dir_all(stage_tmp);
            return Err(Error::new(format!("could not install into {}: {e}", target.display())));
        }
        let _ = fs::remove_dir_all(&backup_tmp);
        Ok((true, preserved))
    } else {
        if let Err(e) = fs::rename(stage_tmp, target) {
            let _ = fs::remove_dir_all(stage_tmp);
            return Err(Error::new(format!("could not install into {}: {e}", target.display())));
        }
        Ok((false, false))
    }
}

fn collect_zip_drop_scripts(zip_path: &Path) -> Result<Vec<StagedDropScript>> {
    const MAX_ZIP_BYTES: u64 = 32 * 1024 * 1024;
    const MAX_SCRIPTS_PER_DROP: usize = 16;

    let meta = fs::metadata(zip_path)?;
    if meta.len() > MAX_ZIP_BYTES {
        return Err(Error::new("ZIP archive exceeds the 32 MiB limit for BSX Lua scripts"));
    }
    let raw = fs::read(zip_path)?;
    let entries = read_zip_entries(&raw)?;

    for (parts, _) in &entries {
        if let Some(last) = parts.last() {
            if let Some(ext) = Path::new(last).extension().and_then(|e| e.to_str()) {
                if is_native_binary_ext(ext) {
                    return Err(Error::new(format!(
                        "ZIP contains {} (native mod or binary). Companion only installs BSX Lua scripts; install this mod with a mod manager (such as DMM) or manually.",
                        parts.join("/")
                    )));
                }
            }
        }
    }

    let mut manifest_prefixes: Vec<Vec<String>> = entries
        .iter()
        .filter(|(parts, _)| {
            !parts.first().is_some_and(|p| p.eq_ignore_ascii_case("__MACOSX"))
                && parts.last().is_some_and(|p| p.eq_ignore_ascii_case("script.json"))
        })
        .map(|(parts, _)| parts[..parts.len() - 1].to_vec())
        .collect();
    manifest_prefixes.sort_by(|a, b| a.len().cmp(&b.len()).then_with(|| a.cmp(b)));

    let mut chosen: Vec<Vec<String>> = Vec::new();
    for pref in manifest_prefixes {
        let nested = chosen.iter().any(|existing| {
            existing.len() <= pref.len() && pref[..existing.len()] == existing[..]
        });
        if !nested {
            chosen.push(pref);
        }
    }
    if chosen.is_empty() {
        return Err(Error::new("No BSX Lua script (script.json) was found in that ZIP archive."));
    }
    if chosen.len() > MAX_SCRIPTS_PER_DROP {
        return Err(Error::new(format!(
            "Archive contains too many BSX Lua scripts ({} > {MAX_SCRIPTS_PER_DROP}).",
            chosen.len()
        )));
    }

    let zip_stem = zip_path
        .file_stem()
        .and_then(|s| s.to_str())
        .unwrap_or("imported_mod");
    let mut out = Vec::with_capacity(chosen.len());
    for pref in chosen {
        let prefix_len = pref.len();
        let mut files: Vec<(PathBuf, Vec<u8>)> = Vec::new();
        let mut manifest_bytes: Option<Vec<u8>> = None;
        for (parts, data) in &entries {
            if parts.len() <= prefix_len || parts[..prefix_len] != pref[..] {
                continue;
            }
            let rel_parts = &parts[prefix_len..];
            if rel_parts.iter().any(|seg| {
                seg.eq_ignore_ascii_case("__MACOSX")
                    || seg.eq_ignore_ascii_case(".DS_Store")
                    || seg.eq_ignore_ascii_case("Thumbs.db")
            }) {
                continue;
            }
            let mut rel = PathBuf::new();
            for seg in rel_parts {
                rel.push(seg);
            }
            if let Some(ext) = rel.extension().and_then(|e| e.to_str()) {
                if is_blocked_script_file_ext(ext) {
                    return Err(Error::new(format!(
                        "Refusing executable or script file {} inside BSX Lua archive.",
                        rel.display()
                    )));
                }
                if ext.eq_ignore_ascii_case("tmp") {
                    continue;
                }
            }
            if rel_parts.len() == 1 && rel_parts[0].eq_ignore_ascii_case("script.json") {
                manifest_bytes = Some(data.clone());
            }
            files.push((rel, data.clone()));
        }
        let mbytes = manifest_bytes
            .ok_or_else(|| Error::new("script.json could not be read from ZIP archive"))?;
        let dir_hint = pref.last().map(String::as_str);
        let fallback_id = dir_hint.unwrap_or(zip_stem);
        let Some((name, version, author, lua_api, changes, native)) =
            parse_manifest_bytes(&mbytes, fallback_id)
        else {
            return Err(Error::new(
                "script.json inside ZIP is missing required name or version fields.",
            ));
        };
        let script_id = derive_drop_script_id(dir_hint, zip_stem, &name);
        out.push(StagedDropScript {
            script_id,
            name,
            version,
            author,
            lua_api,
            changes,
            native,
            source_dir: None,
            files,
        });
    }
    Ok(out)
}

fn scan_folder_for_manifests(
    dir: &Path,
    depth: usize,
    manifests: &mut Vec<PathBuf>,
    visited_files: &mut usize,
) -> Result<()> {
    const MAX_DEPTH: usize = 5;
    const MAX_SCAN_FILES: usize = 2048;

    let mut entries: Vec<fs::DirEntry> = fs::read_dir(dir)?.collect::<std::result::Result<_, _>>()?;
    entries.sort_by_key(|e| e.file_name());
    for entry in entries {
        let name = entry.file_name().to_string_lossy().to_string();
        let path = entry.path();
        if is_symlink_or_junction(&path) {
            continue;
        }
        let meta = fs::symlink_metadata(&path)?;
        if meta.is_dir() {
            if depth >= MAX_DEPTH
                || SKIP_DIRS.iter().any(|d| d.eq_ignore_ascii_case(&name))
                || name.eq_ignore_ascii_case("__MACOSX")
            {
                continue;
            }
            scan_folder_for_manifests(&path, depth + 1, manifests, visited_files)?;
        } else if meta.is_file() {
            *visited_files += 1;
            if *visited_files > MAX_SCAN_FILES {
                return Err(Error::new(
                    "Dropped folder has too many files. Drop a specific BSX Lua script folder or .zip archive instead.",
                ));
            }
            if let Some(ext) = path.extension().and_then(|e| e.to_str()) {
                if is_native_binary_ext(ext) {
                    return Err(Error::new(format!(
                        "Folder contains {} (native mod or binary). Companion only installs BSX Lua scripts; install this mod with a mod manager (such as DMM) or manually.",
                        name
                    )));
                }
            }
            if name.eq_ignore_ascii_case("script.json") {
                manifests.push(dir.to_path_buf());
            }
        }
    }
    Ok(())
}

fn collect_folder_drop_scripts(root: &Path) -> Result<Vec<StagedDropScript>> {
    const MAX_TOTAL_BYTES: usize = 32 * 1024 * 1024;
    const MAX_FILES_PER_SCRIPT: usize = 1024;
    const MAX_SCRIPTS_PER_DROP: usize = 16;

    let mut manifest_dirs = Vec::new();
    let mut visited = 0usize;
    scan_folder_for_manifests(root, 0, &mut manifest_dirs, &mut visited)?;
    manifest_dirs.sort_by(|a, b| {
        a.components()
            .count()
            .cmp(&b.components().count())
            .then_with(|| a.cmp(b))
    });

    let mut chosen: Vec<PathBuf> = Vec::new();
    for dir in manifest_dirs {
        if !chosen.iter().any(|existing| dir.starts_with(existing)) {
            chosen.push(dir);
        }
    }
    if chosen.is_empty() {
        return Err(Error::new("No BSX Lua script (script.json) was found in that folder."));
    }
    if chosen.len() > MAX_SCRIPTS_PER_DROP {
        return Err(Error::new(format!(
            "Folder contains too many BSX Lua scripts ({} > {MAX_SCRIPTS_PER_DROP}).",
            chosen.len()
        )));
    }

    let mut total_bytes = 0usize;
    let mut out = Vec::with_capacity(chosen.len());
    for dir in chosen {
        let mut rels = Vec::new();
        collect_files(&dir, &dir, &mut rels, false)?;
        if rels.len() > MAX_FILES_PER_SCRIPT {
            return Err(Error::new(format!(
                "Script folder {} contains too many files (> {MAX_FILES_PER_SCRIPT}).",
                dir.display()
            )));
        }
        let mut files: Vec<(PathBuf, Vec<u8>)> = Vec::new();
        for rel in rels {
            let lower = rel.to_ascii_lowercase();
            if lower.ends_with(".tmp")
                || lower.ends_with(".zip")
                || lower.ends_with(".ds_store")
                || lower.ends_with("thumbs.db")
            {
                continue;
            }
            let rel_path = PathBuf::from(&rel);
            if let Some(ext) = rel_path.extension().and_then(|e| e.to_str()) {
                if is_blocked_script_file_ext(ext) {
                    return Err(Error::new(format!(
                        "Refusing executable or script file {} inside BSX Lua folder.",
                        rel
                    )));
                }
            }
            let src = dir.join(&rel_path);
            let bytes = fs::read(&src)?;
            total_bytes = total_bytes.saturating_add(bytes.len());
            if total_bytes > MAX_TOTAL_BYTES {
                return Err(Error::new("Dropped BSX Lua script files exceed the 32 MiB limit."));
            }
            files.push((rel_path, bytes));
        }
        let mbytes = fs::read(dir.join("script.json"))?;
        let dir_name = dir.file_name().and_then(|s| s.to_str());
        let fallback = dir_name.unwrap_or("imported_mod");
        let Some((name, version, author, lua_api, changes, native)) =
            parse_manifest_bytes(&mbytes, fallback)
        else {
            return Err(Error::new(format!(
                "{}/script.json is missing required name or version fields.",
                fallback
            )));
        };
        let script_id = derive_drop_script_id(dir_name, fallback, &name);
        out.push(StagedDropScript {
            script_id,
            name,
            version,
            author,
            lua_api,
            changes,
            native,
            source_dir: Some(dir),
            files,
        });
    }
    Ok(out)
}

fn collect_bsx_lua_source(source_path: &Path) -> Result<(&'static str, Vec<StagedDropScript>)> {
    if !source_path.exists() {
        return Err(Error::new(format!("{} does not exist", source_path.display())));
    }
    let (kind, scripts) = if source_path.is_dir() {
        ("folder", collect_folder_drop_scripts(source_path)?)
    } else if source_path.is_file() {
        let name = source_path
            .file_name()
            .and_then(|s| s.to_str())
            .unwrap_or("");
        if name.eq_ignore_ascii_case("script.json") {
            let parent = source_path
                .parent()
                .ok_or_else(|| Error::new("script.json has no parent folder"))?;
            ("folder", collect_folder_drop_scripts(parent)?)
        } else {
            let ext = source_path
                .extension()
                .and_then(|e| e.to_str())
                .unwrap_or("")
                .to_ascii_lowercase();
            match ext.as_str() {
                "zip" => ("zip", collect_zip_drop_scripts(source_path)?),
                "7z" | "rar" => {
                    return Err(Error::new(
                        "Extract .7z or .rar archives first, then drop the BSX Lua script folder here.",
                    ));
                }
                "pak" => {
                    return Err(Error::new(
                        "Companion only installs BSX Lua scripts. Install .pak mods with a mod manager (such as DMM) or in your game's paks folder.",
                    ));
                }
                "asi" | "dll" | "exe" => {
                    return Err(Error::new(
                        "Companion only installs BSX Lua scripts. Place .asi mods in bin64 or install them with a mod manager (such as DMM).",
                    ));
                }
                _ => {
                    return Err(Error::new(
                        "Drop a BSX Lua script .zip archive or a folder containing script.json.",
                    ));
                }
            }
        }
    } else {
        return Err(Error::new("Drop a BSX Lua script .zip archive or folder."));
    };

    let mut seen: BTreeSet<String> = BTreeSet::new();
    for s in &scripts {
        if !seen.insert(s.script_id.to_ascii_lowercase()) {
            return Err(Error::new(format!(
                "Archive or folder contains duplicate BSX Lua script id {:?}.",
                s.script_id
            )));
        }
    }
    Ok((kind, scripts))
}

fn same_directory(a: &Path, b: &Path) -> bool {
    fs::canonicalize(a)
        .and_then(|ca| fs::canonicalize(b).map(|cb| ca == cb))
        .unwrap_or(false)
}

pub fn inspect_bsx_lua_source(source_path: &Path, bin64: &Path) -> Result<ScriptDropPreview> {
    let (kind, staged) = collect_bsx_lua_source(source_path)?;
    let bin64 = doctor::normalize_game_path(bin64);
    let scripts_dir = bin64.join("BSX").join("scripts");
    let disabled_dir = bin64.join("BSX").join("scripts_disabled");

    let mut candidates = Vec::with_capacity(staged.len());
    for s in staged {
        let target = scripts_dir.join(&s.script_id);
        let disabled = disabled_dir.join(&s.script_id);
        let existing_linked = is_symlink_or_junction(&target);
        let already_installed = target.exists() || existing_linked;
        let existing_disabled = disabled.exists();
        let same_location = s
            .source_dir
            .as_deref()
            .is_some_and(|src| target.exists() && same_directory(src, &target));
        let existing_version = if target.is_dir() && !existing_linked {
            manifest_summary(&target, &s.script_id).map(|(_, ver, _, _, _)| ver)
        } else if disabled.is_dir() && !is_symlink_or_junction(&disabled) {
            manifest_summary(&disabled, &s.script_id).map(|(_, ver, _, _, _)| ver)
        } else {
            None
        };
        let has_user_data =
            target.is_dir() && !existing_linked && has_preserved_user_data(&target);
        candidates.push(ScriptDropCandidate {
            script_id: s.script_id,
            name: s.name,
            version: s.version,
            author: s.author,
            lua_api: s.lua_api,
            changes: s.changes,
            native: s.native,
            file_count: s.files.len(),
            already_installed,
            existing_version,
            existing_disabled,
            existing_linked,
            has_user_data,
            same_location,
            target_folder: target.display().to_string(),
        });
    }

    Ok(ScriptDropPreview {
        source_path: source_path.display().to_string(),
        source_kind: kind.to_string(),
        scripts: candidates,
    })
}

pub fn install_bsx_lua_source(source_path: &Path, bin64: &Path) -> Result<ScriptInstallOutcome> {
    let (_, staged) = collect_bsx_lua_source(source_path)?;
    let bin64 = doctor::normalize_game_path(bin64);
    let scripts_dir = bin64.join("BSX").join("scripts");

    let mut installed = Vec::new();
    let mut skipped_linked = Vec::new();
    let mut skipped_same = Vec::new();

    for (idx, s) in staged.into_iter().enumerate() {
        let target = scripts_dir.join(&s.script_id);
        if is_symlink_or_junction(&target) {
            skipped_linked.push(s.script_id);
            continue;
        }
        if s.source_dir
            .as_deref()
            .is_some_and(|src| target.exists() && same_directory(src, &target))
        {
            skipped_same.push(s.script_id);
            continue;
        }

        let stage_tmp = scripts_dir.join(format!(
            ".import-{}-{}-{}",
            s.script_id,
            std::process::id(),
            idx
        ));
        let _ = fs::remove_dir_all(&stage_tmp);
        fs::create_dir_all(&stage_tmp)?;
        for (rel, data) in &s.files {
            let out = stage_tmp.join(rel);
            if let Some(parent) = out.parent() {
                fs::create_dir_all(parent)?;
            }
            fs::write(&out, data)?;
        }
        let Some((_, _, _, changes, native)) = manifest_summary(&stage_tmp, &s.script_id) else {
            let _ = fs::remove_dir_all(&stage_tmp);
            return Err(Error::new(format!(
                "{}/script.json is missing required name or version fields.",
                s.script_id
            )));
        };

        let (updated, preserved_user_data) = commit_staged_dir(&stage_tmp, &target)?;
        let needs_approval = list_installed_scripts(&bin64)
            .ok()
            .and_then(|list| list.into_iter().find(|it| it.id == s.script_id && it.enabled))
            .map(|it| it.needs_approval)
            .unwrap_or(changes || native);

        installed.push(ScriptInstallItem {
            script_id: s.script_id,
            name: s.name,
            version: s.version,
            target_folder: target.display().to_string(),
            files_installed: s.files.len(),
            updated,
            preserved_user_data,
            changes,
            native,
            needs_approval,
        });
    }

    if installed.is_empty() {
        if !skipped_linked.is_empty() {
            return Err(Error::new(format!(
                "Cannot overwrite linked folder {} (possibly managed by a mod manager). Update or remove it there instead.",
                skipped_linked.join(", ")
            )));
        }
        if !skipped_same.is_empty() {
            return Err(Error::new(format!(
                "{} is already installed in place.",
                skipped_same.join(", ")
            )));
        }
        return Err(Error::new("No BSX Lua scripts were installed."));
    }

    Ok(ScriptInstallOutcome {
        source_path: source_path.display().to_string(),
        installed,
    })
}

pub fn remove_installed_script(bin64: &Path, id: &str) -> Result<RemoveScriptOutcome> {
    if !valid_script_id(id) {
        return Err(Error::new(format!("invalid script id {id:?}")));
    }
    let bin64 = doctor::normalize_game_path(bin64);
    let active_dir = bin64.join("BSX").join("scripts").join(id);
    let disabled_dir = bin64.join("BSX").join("scripts_disabled").join(id);

    if is_symlink_or_junction(&active_dir) || is_symlink_or_junction(&disabled_dir) {
        return Err(Error::new(format!(
            "BSX\\scripts\\{id} is a symlink or junction (often managed by a mod manager). Remove it there instead."
        )));
    }
    let has_active = active_dir.is_dir();
    let has_disabled = disabled_dir.is_dir();
    if !has_active && !has_disabled {
        return Err(Error::new(format!("installed script {id:?} was not found")));
    }

    let name = if has_active {
        manifest_summary(&active_dir, id).map(|(n, _, _, _, _)| n)
    } else {
        manifest_summary(&disabled_dir, id).map(|(n, _, _, _, _)| n)
    }
    .unwrap_or_else(|| id.to_string());

    if has_active {
        fs::remove_dir_all(&active_dir).map_err(|e| {
            Error::new(format!(
                "could not remove {}: {e} (close the game or any editor using files in that folder and try again)",
                active_dir.display()
            ))
        })?;
    }
    if has_disabled {
        fs::remove_dir_all(&disabled_dir).map_err(|e| {
            Error::new(format!(
                "could not remove {}: {e}",
                disabled_dir.display()
            ))
        })?;
    }

    // Clear stale approval entries in BSX.Lua.dll.ini if present.
    let ini_path = bin64.join("BSX").join("plugins").join("BSX.Lua.dll.ini");
    if ini_path.is_file() {
        if let Ok(orig) = read_text_utf8_or_utf16(&ini_path) {
            let mut ini = remove_ini_key(&orig, "Changes", id);
            ini = remove_ini_key(&ini, "Changes.SHA256", id);
            ini = remove_ini_key(&ini, "Native", id);
            ini = remove_ini_key(&ini, "Native.SHA256", id);
            if ini != orig {
                let tmp = ini_path.with_extension("ini.tmp");
                fs::write(&tmp, ini.as_bytes())?;
                fs::rename(&tmp, &ini_path)?;
            }
        }
    }

    Ok(RemoveScriptOutcome {
        script_id: id.to_string(),
        name,
        removed_active: has_active,
        removed_disabled: has_disabled,
    })
}

/// Installs Studio's lightweight `lib/kit.lua` helper module into a script folder.
pub fn install_helper_kit(folder: &Path) -> Result<String> {
    if !folder.is_dir() {
        return Err(Error::new(format!("{} is not a folder", folder.display())));
    }
    let rel = PathBuf::from("lib").join("kit.lua");
    let dst = folder.join(&rel);
    if let Some(p) = dst.parent() {
        fs::create_dir_all(p)?;
    }
    fs::write(&dst, crate::scaffold::LUA_HELPER_KIT)?;
    Ok(rel.to_string_lossy().replace('\\', "/"))
}

/// Renders a focused engineering prompt so an AI coding agent can build or extend a BSX Lua script
/// directly in `folder` using CDAL Studio's MCP server, helper kit, and offline checks.
pub fn render_lua_agent_prompt(
    folder: &Path,
    goal: &str,
    sdk: Option<&Path>,
    game: Option<&Path>,
) -> String {
    let manifest = fs::read_to_string(folder.join("script.json")).unwrap_or_default();
    let files = list_files(folder).unwrap_or_default();
    let has_kit = folder.join("lib/kit.lua").is_file();
    let sdk_str = sdk
        .map(|p| p.display().to_string())
        .unwrap_or_else(|| "(configure SDK folder in CDAL Studio if needed)".into());
    let game_str = game
        .map(|p| p.display().to_string())
        .unwrap_or_else(|| "(configure game bin64 folder in CDAL Studio)".into());
    let goal_txt = goal.trim();
    let goal_section = if goal_txt.is_empty() {
        "Inspect this BSX Lua script and improve or extend it cleanly."
    } else {
        goal_txt
    };

    format!(
        "# BSX Lua Mod Task (Crimson Desert / CDAL Studio)\n\n\
         ## Goal\n{goal_section}\n\n\
         ## Workspace\n\
         - Script folder: `{}`\n\
         - CDAL SDK: `{sdk_str}`\n\
         - Game bin64: `{game_str}`\n\
         - Current files: {}\n\
         - Helper kit present (`lib/kit.lua`): {}\n\n\
         ## script.json\n```json\n{}\n```\n\n\
         ## Rules & Best Practices\n\
         1. Use `bsx/lua/types/bsx.lua` and Studio MCP tools (`list_bsx_lua_api`, `search_table`, `inspect_game`, `watch_events`, `check_script`, `test_script_offline`) instead of guessing API names or raw table rows.\n\
         2. Keep `main.lua` and each `require()` module at or below 256 KiB (262144 bytes) per file. For older hosts keep each at or below 64 KiB. Split helpers into modules such as `lib/kit.lua` with `require('lib.kit')`. Review and reapprove changed source for Changes or Native scripts.\n\
         3. Keep `script.json` accurate: declare only needed `uses` (`ui`, `player`, `snapshots`, `positions`, `world`, `inventory`, `definitions`, `combat`, `server_commands`), set `changes: true` if calling mutators, and keep `on_unload()` reverting any active `game.tweaks.*` / `game.gameplay.*` overrides.\n\
         4. Debounce `config.save()` on sliders (e.g. `kit.settings` or `bsx.every(350)`), guard UI/HUD overlays with `game.ui.state()` (`world_map_open`, `menu_open`, `in_cutscene`), and stay within `BSX.Lua.UI/5` (128 widgets/panel).\n\
         5. Avoid watchdog and catalog-cap pitfalls: gate `bsx.on(\"frame\", ...)` work on `world_ready`, use `os.clock()` instead of per-frame `bsx.system.info()`/`bsx.memory.info()`/`bsx.fs.*`, call `bsx.i18n.load()` once at module top level (not inside `language_changed`), and check `docs/pitfalls/README.md` before adding new host loops.\n\
         6. Never invent addresses or byte patterns. Verify with `check_script` and `test_script_offline` (or `cdal-studio check` / `bsx-lua-run --mock-world`) before finishing.\n",
        folder.display(),
        if files.is_empty() { "(none yet)".into() } else { files.join(", ") },
        if has_kit { "yes (use `local kit = require('lib.kit')`)" } else { "no (create or install via Studio `+ Helper Kit` if helpful)" },
        if manifest.trim().is_empty() { "{}" } else { manifest.trim() },
    )
}

pub fn deploy_preflight(source_dir: &Path, bin64: &Path) -> Result<PreflightReport> {
    let bin64 = doctor::normalize_game_path(bin64);
    let mut uses: Vec<String> = Vec::new();
    let mut manifest_changes = false;
    let mut manifest_data_only = false;
    let sj_path = source_dir.join("script.json");
    if sj_path.is_file() {
        let raw = fs::read_to_string(&sj_path)?;
        if let Ok(v) = serde_json::from_str::<Value>(&raw) {
            manifest_changes = v.get("changes").and_then(|b| b.as_bool()).unwrap_or(false);
            manifest_data_only = v.get("data_only").and_then(|b| b.as_bool()).unwrap_or(false);
            if let Some(arr) = v.get("uses").and_then(|u| u.as_array()) {
                for item in arr {
                    if let Some(s) = item.as_str() {
                        uses.push(s.to_string());
                    }
                }
            }
        }
    }

    let mut rels = Vec::new();
    if source_dir.is_dir() {
        collect_files(source_dir, source_dir, &mut rels, true)?;
    }
    let mut lua_text = String::new();
    for rel in rels {
        if rel.to_ascii_lowercase().ends_with(".lua") {
            if let Ok(t) = fs::read_to_string(source_dir.join(&rel)) {
                lua_text.push_str(&t);
                lua_text.push('\n');
            }
        }
    }

    let need_snap = uses.iter().any(|u| u == "snapshots")
        || lua_text.contains("game.companions")
        || lua_text.contains("game.actors")
        || lua_text.contains("game.targeting")
        || lua_text.contains("game.projectiles.launch_vfx")
        || lua_text.contains("game.player_state")
        || lua_text.contains("game.focused_player")
        || lua_text.contains("character_changed")
        || lua_text.contains("weapon_draw")
        || lua_text.contains("game.stats.read")
        || lua_text.contains("game.position")
        || lua_text.contains("game.player_position")
        || lua_text.contains("game.in_cutscene")
        || lua_text.contains("game.world.target")
        || lua_text.contains("game.world.map_marker")
        || lua_text.contains("game.world.tracked_destination")
        || lua_text.contains("game.world.ground_height")
        || lua_text.contains("game.world.raycast")
        || lua_text.contains("game.world.map_zoom")
        || lua_text.contains("game.world.time")
        || lua_text.contains("game.weather.")
        || lua_text.contains("game.camera.pose")
        || lua_text.contains("game.camera.dof")
        || lua_text.contains("game.appearance.parts")
        || lua_text.contains("game.appearance.customization")
        || crate::check::LOOK_READS.iter().any(|name| lua_text.contains(name))
        || crate::check::PLAYER_LINK_EVENTS.iter().any(|name| lua_text.contains(name))
        || crate::check::STATE_READS.iter().any(|name| lua_text.contains(name))
        || lua_text.contains("game.ui.observed_panels")
        || lua_text.contains("game.ui.state")
        || lua_text.contains("game.combat.")
        || lua_text.contains("game.categories.")
        || lua_text.contains("game.audio.")
        || lua_text.contains("game.render.")
        || lua_text.contains("game.buffs.")
        || lua_text.contains("game.quests.")
        || lua_text.contains("game.factions.")
        || lua_text.contains("game.tables.")
        || lua_text.contains("game.recipes.");

    let tweaks_path = source_dir.join("tweaks.json");
    let has_tweaks = tweaks_path.is_file();
    let tweaks_needs_server = has_tweaks && tweaks_requires_server_commands(&tweaks_path);
    let is_strings_only_pack = manifest_data_only && has_tweaks && !tweaks_needs_server;

    let need_cmd = (manifest_changes && !is_strings_only_pack)
        || tweaks_needs_server
        || uses.iter().any(|u| u == "server_commands" || u == "server_stats" || u == "combat")
        || lua_text.contains("game.stats.add")
        || lua_text.contains("game.equipment.")
        || lua_text.contains("game.world.set_")
        || lua_text.contains("game.world.reset_")
        || lua_text.contains("game.world.teleport")
        || lua_text.contains("game.gameplay.set_")
        || lua_text.contains("game.movement.set_")
        || lua_text.contains("game.camera.set_")
        || lua_text.contains("game.appearance.set_")
        || lua_text.contains("game.appearance.clear_")
        || lua_text.contains("game.appearance.apply_preset")
        || lua_text.contains("game.appearance.apply(")
        || lua_text.contains("game.appearance.rebuild")
        || lua_text.contains("game.hooks.add")
        || lua_text.contains("game.tweaks.set_")
        || lua_text.contains("game.tweaks.revert_")
        || lua_text.contains("game.input.set_capture")
        || lua_text.contains("game.ui.open_panel")
        || lua_text.contains("game.ui.close_panel")
        || lua_text.contains("game.ui.set_")
        || lua_text.contains("game.ui.add_class")
        || lua_text.contains("game.ui.remove_class")
        || lua_text.contains("game.ui.clear_hud_overrides")
        || lua_text.contains("game.camera.reset_rig")
        || lua_text.contains("game.input.set_gamepad_camera")
        || lua_text.contains("game.input.reset_gamepad_camera")
        || lua_text.contains("game.blood.set_")
        || lua_text.contains("game.blood.configure")
        || lua_text.contains("game.blood.reset")
        || lua_text.contains("game.blood.clear_spawned_blood")
        || lua_text.contains("game.blood.clean_player_blood")
        || lua_text.contains("game.physics.set_")
        || lua_text.contains("game.physics.reset")
        || lua_text.contains("game.physics.trigger_ragdoll")
        || lua_text.contains("game.physics.trigger_fall")
        || lua_text.contains("game.physics.apply_ragdoll_impulse")
        || lua_text.contains("game.physics.blast_ragdolls")
        || lua_text.contains("game.physics.wake_area")
        || lua_text.contains("game.physics.break_radius")
        || lua_text.contains("game.physics.blast_bodies")
        || lua_text.contains("game.physics.vortex_step")
        || lua_text.contains("game.physics.antigrav_pulse")
        || lua_text.contains("game.physics.apply_bone_impulse")
        || lua_text.contains("game.audio.play")
        || lua_text.contains("game.audio.stop")
        || lua_text.contains("game.render.set_")
        || lua_text.contains("game.render.reset_")
        || lua_text.contains("game.vfx.")
        || lua_text.contains("game.buffs.apply")
        || lua_text.contains("game.buffs.remove")
        || lua_text.contains("game.pet.")
        || lua_text.contains("game.vehicle.")
        || lua_text.contains("game.inventory.add")
        || lua_text.contains("game.inventory.remove");

    let need_overlay = uses.iter().any(|u| u == "ui") || lua_text.contains("bsx.ui") || lua_text.contains("bsx.draw");
    let need_cosave = lua_text.contains("bsx.save");
    let need_keys = uses.iter().any(|u| u == "key")
        || lua_text.contains("bsx.hotkey")
        || lua_text.contains("bsx.on(\"key\"")
        || lua_text.contains("bsx.on('key'");
    let need_gamepad = uses.iter().any(|u| u == "gamepad")
        || lua_text.contains("bsx.on(\"gamepad\"")
        || lua_text.contains("bsx.on('gamepad'");

    let mut wants: Vec<(&str, String)> = Vec::new();
    if need_cmd {
        wants.push(("Lua.ServerCommands", tr("Required for gameplay, world, camera, stats, and equipment changes", &[])));
    }
    if need_snap {
        wants.push(("Lua.SnapshotProvider", tr("Required for player, actor, target, raycast, and observer snapshots", &[])));
    }
    if need_overlay {
        wants.push(("Overlay.Enabled", tr("Required to draw bsx.ui panels, HUDs, and toasts in game", &[])));
    }
    if need_cosave {
        wants.push(("BSX.CoSave", tr("Required by bsx.save for per-save slot persistence", &[])));
    }
    if need_keys {
        wants.push(("BSX.Keys", tr("Required by bsx.hotkey keyboard listeners", &[])));
    }
    if need_gamepad {
        wants.push(("BSX.Gamepad", tr("Required for gamepad button events", &[])));
    }

    let cfg = bsx_config::read(&bin64);
    let mut items = Vec::new();
    let mut missing_count = 0usize;
    for (key, reason) in wants {
        if let Some(entry) = cfg.settings.iter().find(|s| s.key == key) {
            let ok = entry.value == "1";
            if !ok {
                missing_count += 1;
            }
            items.push(PreflightItem {
                key: entry.key.clone(),
                file: entry.file.clone(),
                section: entry.section.clone(),
                ini_key: entry.ini_key.clone(),
                wanted: "1".into(),
                current: entry.value.clone(),
                ok,
                reason,
            });
        }
    }
    Ok(PreflightReport {
        items,
        missing_count,
    })
}

pub fn find_lua_runner_candidates(sdk: Option<&Path>) -> Vec<PathBuf> {
    let exe_name = if cfg!(windows) { "bsx-lua-run.exe" } else { "bsx-lua-run" };
    let mut raw: Vec<PathBuf> = Vec::new();
    // Prefer the runner bundled with or built alongside this CDAL Companion binary
    // before an external SDK folder, which may point at an older release.
    if let Ok(exe) = std::env::current_exe() {
        if let Some(dir) = exe.parent() {
            raw.push(dir.join("resources").join("bsx").join("bin").join(exe_name));
            raw.push(dir.join(exe_name));
            raw.push(dir.join("bsx").join("bin").join(exe_name));
            for anc in dir.ancestors().take(7) {
                raw.push(anc.join("build").join("bsx").join("lua").join("Release").join(exe_name));
                raw.push(anc.join("build").join("bsx").join("lua").join("Debug").join(exe_name));
                raw.push(anc.join("bsx").join("bin").join(exe_name));
            }
        }
    }
    #[cfg(debug_assertions)]
    {
        let repo_root = PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("../..");
        raw.push(repo_root.join("build").join("bsx").join("lua").join("Release").join(exe_name));
        raw.push(repo_root.join("build").join("bsx").join("lua").join("Debug").join(exe_name));
    }
    if let Some(s) = sdk {
        raw.push(s.join("bsx").join("bin").join(exe_name));
        raw.push(s.join("build").join("bsx").join("lua").join("Release").join(exe_name));
        raw.push(s.join("tools").join(exe_name));
    }
    if let Ok(cwd) = std::env::current_dir() {
        for anc in cwd.ancestors().take(7) {
            raw.push(anc.join("build").join("bsx").join("lua").join("Release").join(exe_name));
            raw.push(anc.join("build").join("bsx").join("lua").join("Debug").join(exe_name));
            raw.push(anc.join("bsx").join("bin").join(exe_name));
        }
    }
    if let Ok(path_var) = std::env::var("PATH") {
        for dir in std::env::split_paths(&path_var) {
            raw.push(dir.join(exe_name));
        }
    }
    let mut seen: BTreeSet<String> = BTreeSet::new();
    let mut out: Vec<PathBuf> = Vec::new();
    for p in raw {
        if !p.is_file() {
            continue;
        }
        let canon = fs::canonicalize(&p).unwrap_or_else(|_| p.clone());
        let key = if cfg!(windows) {
            canon.to_string_lossy().to_ascii_lowercase()
        } else {
            canon.to_string_lossy().into_owned()
        };
        if seen.insert(key) {
            out.push(p);
        }
    }
    out
}

pub fn find_lua_runner(sdk: Option<&Path>) -> Option<PathBuf> {
    find_lua_runner_candidates(sdk).into_iter().next()
}

fn parse_offline_output(stdout: &str, stderr: &str) -> (Vec<OfflineScriptSummary>, Vec<OfflinePanelSummary>, Vec<String>) {
    enum Section {
        None,
        Scripts,
        Panels,
        Toasts,
    }
    let mut section = Section::None;
    let mut scripts = Vec::new();
    let mut panels = Vec::new();
    let mut lines: Vec<String> = Vec::new();

    for raw in stdout.lines() {
        let trimmed = raw.trim();
        lines.push(raw.to_string());
        if trimmed == "scripts at the end:" {
            section = Section::Scripts;
            continue;
        }
        if trimmed.starts_with("ui panels:") {
            section = Section::Panels;
            continue;
        }
        if trimmed.starts_with("toasts:") {
            section = Section::Toasts;
            continue;
        }
        if trimmed.starts_with("Mock-world run only:") || trimmed.starts_with("Offline run only:") || trimmed.is_empty() {
            section = Section::None;
            continue;
        }
        match section {
            Section::Scripts => {
                if let Some((lhs, rhs)) = trimmed.split_once("): ") {
                    if let Some((folder, name)) = lhs.split_once(" (") {
                        let state = rhs.split(';').next().unwrap_or(rhs).trim().to_string();
                        scripts.push(OfflineScriptSummary {
                            folder: folder.trim().to_string(),
                            name: name.trim().to_string(),
                            state,
                            detail: rhs.to_string(),
                        });
                    }
                }
            }
            Section::Panels => {
                if let Some(after_open) = trimmed.strip_prefix('[') {
                    if let Some((owner, rest)) = after_open.split_once("] ") {
                        if let Some((title, counts)) = rest.rsplit_once(" (") {
                            let nums = counts.trim_end_matches(" widgets)").trim_end_matches(')');
                            if let Some((w_str, m_str)) = nums.split_once('/') {
                                if let (Ok(w), Ok(m)) = (w_str.parse::<u32>(), m_str.parse::<u32>()) {
                                    panels.push(OfflinePanelSummary {
                                        owner: owner.to_string(),
                                        title: title.to_string(),
                                        widgets: w,
                                        max_widgets: m,
                                    });
                                }
                            }
                        }
                    }
                }
            }
            Section::None | Section::Toasts => {}
        }
    }
    for err_line in stderr.lines() {
        if !err_line.trim().is_empty() {
            lines.push(format!("stderr: {err_line}"));
        }
    }
    (scripts, panels, lines)
}

pub fn run_offline_test(source_dir: &Path, sdk: Option<&Path>) -> Result<OfflineTestOutcome> {
    if !source_dir.join("script.json").is_file() {
        return Err(Error::new("source folder has no script.json"));
    }
    let runner = find_lua_runner(sdk).ok_or_else(|| {
        Error::new(tr(
            "bsx-lua-run.exe not found (reinstall CDAL Studio, choose the CDAL SDK folder in Set up, or build bsx_lua_run).",
            &[],
        ))
    })?;
    let started = Instant::now();
    let mut cmd = Command::new(&runner);
    cmd.arg(source_dir)
        .arg("--mock-world")
        .arg("--fast")
        .arg("--seconds")
        .arg("1")
        .stdout(Stdio::piped())
        .stderr(Stdio::piped());
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        const CREATE_NO_WINDOW: u32 = 0x0800_0000;
        cmd.creation_flags(CREATE_NO_WINDOW);
    }
    let mut child = cmd.spawn().map_err(|e| Error::new(format!("{}: {e}", runner.display())))?;
    let out_pipe = child.stdout.take();
    let err_pipe = child.stderr.take();
    let out_reader = std::thread::spawn(move || {
        let mut buf = Vec::new();
        if let Some(mut p) = out_pipe {
            let _ = p.read_to_end(&mut buf);
        }
        buf
    });
    let err_reader = std::thread::spawn(move || {
        let mut buf = Vec::new();
        if let Some(mut p) = err_pipe {
            let _ = p.read_to_end(&mut buf);
        }
        buf
    });
    let deadline = Duration::from_secs(30);
    let status = loop {
        match child.try_wait() {
            Ok(Some(s)) => break s,
            Ok(None) => {
                if started.elapsed() >= deadline {
                    let _ = child.kill();
                    let _ = child.wait();
                    return Err(Error::new(tr("Offline test timed out after 30 seconds.", &[])));
                }
                std::thread::sleep(Duration::from_millis(25));
            }
            Err(e) => return Err(Error::new(format!("{}: {e}", runner.display()))),
        }
    };
    let duration_ms = started.elapsed().as_millis() as u64;
    let exit_code = status.code().unwrap_or(-1);
    let stdout_raw = out_reader.join().unwrap_or_default();
    let stderr_raw = err_reader.join().unwrap_or_default();
    let stdout = String::from_utf8_lossy(&stdout_raw);
    let stderr = String::from_utf8_lossy(&stderr_raw);
    let (scripts, panels, mut lines) = parse_offline_output(&stdout, &stderr);
    if exit_code == -1073741515 {
        lines.insert(
            0,
            tr(
                "bsx-lua-run.exe failed to start (0xC0000135: missing Visual C++ runtime DLL). Install Microsoft Visual C++ 2015-2022 x64 Redistributable.",
                &[],
            ),
        );
    }
    Ok(OfflineTestOutcome {
        ok: status.success(),
        exit_code,
        runner_path: runner.display().to_string(),
        duration_ms,
        scripts,
        panels,
        lines,
    })
}

pub const MAX_UI_SKIN_JSON_BYTES: usize = 64 * 1024;
pub const UI_DUMP_JSON_PREFIX: &str = "BSX_UI_DUMP_JSON:";

/// Strict single-segment owner validation for `BSX/ui_skins/<owner>.json`.
/// Accepts 1..=63 ASCII characters `[A-Za-z0-9_.-]` with no `..`, no leading/trailing `.`,
/// and no path separators or colons.
pub fn valid_ui_skin_owner(owner: &str) -> bool {
    !owner.is_empty()
        && owner.len() <= 63
        && !owner.starts_with('.')
        && !owner.ends_with('.')
        && !owner.contains("..")
        && owner
            .bytes()
            .all(|b| b.is_ascii_alphanumeric() || matches!(b, b'_' | b'.' | b'-'))
}

/// Validates a `bsx.skin/1` JSON payload (non-empty, <= 64 KiB, valid JSON object).
pub fn validate_ui_skin_json(json: &str) -> std::result::Result<Value, String> {
    if json.len() > MAX_UI_SKIN_JSON_BYTES {
        return Err(format!(
            "skin JSON exceeds {} KiB limit ({} bytes)",
            MAX_UI_SKIN_JSON_BYTES / 1024,
            json.len()
        ));
    }
    let text = json.strip_prefix('\u{feff}').unwrap_or(json).trim();
    if text.is_empty() {
        return Err("skin JSON is empty".to_string());
    }
    let val: Value = serde_json::from_str(text).map_err(|e| format!("invalid skin JSON: {e}"))?;
    let Some(obj) = val.as_object() else {
        return Err("skin JSON root must be an object".to_string());
    };
    if let Some(schema) = obj.get("schema") {
        if schema.as_str() != Some("bsx.skin/1") {
            return Err(format!(
                "unsupported skin schema {schema} (expected \"bsx.skin/1\")"
            ));
        }
    }
    if let Some(width) = val.pointer("/window/section_min_width") {
        if !width.as_f64().is_some_and(|n| (0.0..=4096.0).contains(&n)) {
            return Err("window.section_min_width must be between 0 and 4096".into());
        }
    }
    Ok(val)
}

fn ui_skins_dir(game_dir: &Path) -> std::result::Result<PathBuf, String> {
    if game_dir.as_os_str().is_empty() {
        return Err("game folder is required".to_string());
    }
    let bin64 = doctor::normalize_game_path(game_dir);
    let bsx_dir = bin64.join("BSX");
    if is_symlink_or_junction(&bsx_dir) {
        return Err(format!("{} is a symlink or junction", bsx_dir.display()));
    }
    let dir = bsx_dir.join("ui_skins");
    if is_symlink_or_junction(&dir) {
        return Err(format!("{} is a symlink or junction", dir.display()));
    }
    Ok(dir)
}

fn ui_skin_file_path(game_dir: &Path, owner: &str) -> std::result::Result<PathBuf, String> {
    if !valid_ui_skin_owner(owner) {
        return Err(format!(
            "invalid skin owner {owner:?}: must be 1..63 ASCII characters [A-Za-z0-9_.-] without '..' or path separators"
        ));
    }
    let dir = ui_skins_dir(game_dir)?;
    let path = dir.join(format!("{owner}.json"));
    if is_symlink_or_junction(&path) {
        return Err(format!("{} is a symlink or junction", path.display()));
    }
    Ok(path)
}

/// Loads `<game_bin64>/BSX/ui_skins/<owner>.json` if present (never touches script folders).
pub fn load_ui_skin(game_dir: &Path, owner: &str) -> std::result::Result<Option<String>, String> {
    let path = ui_skin_file_path(game_dir, owner)?;
    if !path.exists() {
        return Ok(None);
    }
    let meta = fs::metadata(&path).map_err(|e| format!("could not inspect {}: {e}", path.display()))?;
    if !meta.is_file() {
        return Err(format!("{} is not a regular file", path.display()));
    }
    if meta.len() > MAX_UI_SKIN_JSON_BYTES as u64 {
        return Err(format!(
            "{} exceeds {} KiB skin size limit",
            path.display(),
            MAX_UI_SKIN_JSON_BYTES / 1024
        ));
    }
    let raw = fs::read_to_string(&path).map_err(|e| format!("could not read {}: {e}", path.display()))?;
    let clean = raw.strip_prefix('\u{feff}').unwrap_or(&raw).to_string();
    Ok(Some(clean))
}

/// Atomically saves validated skin JSON to `<game_bin64>/BSX/ui_skins/<owner>.json`
/// without modifying any script folder files.
pub fn save_ui_skin(game_dir: &Path, owner: &str, json: &str) -> std::result::Result<PathBuf, String> {
    use std::sync::atomic::{AtomicU64, Ordering};
    static TMP_SEQ: AtomicU64 = AtomicU64::new(1);

    let _ = validate_ui_skin_json(json)?;
    let path = ui_skin_file_path(game_dir, owner)?;
    let parent = path
        .parent()
        .ok_or_else(|| "invalid skin target directory".to_string())?;
    fs::create_dir_all(parent).map_err(|e| format!("could not create {}: {e}", parent.display()))?;
    if is_symlink_or_junction(parent) || is_symlink_or_junction(&path) {
        return Err(format!("refusing to write through symlink or junction at {}", path.display()));
    }

    let seq = TMP_SEQ.fetch_add(1, Ordering::Relaxed);
    let tmp = parent.join(format!(".{owner}.{}.{seq}.tmp", std::process::id()));
    fs::write(&tmp, json.as_bytes())
        .map_err(|e| format!("could not write temporary skin file {}: {e}", tmp.display()))?;

    let mut last_err = None;
    for attempt in 0..4 {
        match fs::rename(&tmp, &path) {
            Ok(()) => return Ok(path),
            Err(e) => {
                if attempt < 3 && e.kind() == std::io::ErrorKind::PermissionDenied {
                    std::thread::sleep(Duration::from_millis(15));
                    last_err = Some(e);
                    continue;
                }
                last_err = Some(e);
                break;
            }
        }
    }
    let _ = fs::remove_file(&tmp);
    Err(format!(
        "could not save skin to {}: {}",
        path.display(),
        last_err
            .map(|e| e.to_string())
            .unwrap_or_else(|| "unknown error".to_string())
    ))
}

/// Deletes `<game_bin64>/BSX/ui_skins/<owner>.json` if present, returning whether a file was removed.
pub fn delete_ui_skin(game_dir: &Path, owner: &str) -> std::result::Result<bool, String> {
    let path = ui_skin_file_path(game_dir, owner)?;
    if !path.exists() {
        return Ok(false);
    }
    fs::remove_file(&path).map_err(|e| format!("could not delete {}: {e}", path.display()))?;
    Ok(true)
}

/// Lists valid skin owner names stored in `<game_bin64>/BSX/ui_skins/*.json`.
pub fn list_ui_skins(game_dir: &Path) -> std::result::Result<Vec<String>, String> {
    let dir = ui_skins_dir(game_dir)?;
    if !dir.is_dir() {
        return Ok(Vec::new());
    }
    let mut owners = Vec::new();
    let entries = fs::read_dir(&dir).map_err(|e| format!("could not read {}: {e}", dir.display()))?;
    for entry in entries.flatten() {
        let p = entry.path();
        if is_symlink_or_junction(&p) || !p.is_file() {
            continue;
        }
        let Some(name) = entry.file_name().to_str().map(str::to_string) else {
            continue;
        };
        let Some(stem) = name.strip_suffix(".json").or_else(|| name.strip_suffix(".JSON")) else {
            continue;
        };
        if valid_ui_skin_owner(stem) {
            owners.push(stem.to_string());
        }
    }
    owners.sort();
    owners.dedup();
    Ok(owners)
}

/// Maps Studio locale codes (e.g. `"en"`, `"de"`, `"zh-CN"`) or canonical game codes
/// (`"ENG"`, `"GER"`, `"ZHO-CN"`) to one of the 15 codes accepted by `bsx-lua-run --language`.
pub fn map_language_for_lua_runner(raw: &str) -> Option<&'static str> {
    let up: String = raw
        .trim()
        .chars()
        .map(|c| if c == '_' { '-' } else { c.to_ascii_uppercase() })
        .collect();
    match up.as_str() {
        "ENG" | "EN" | "EN-US" | "EN-GB" => Some("ENG"),
        "GER" | "DE" | "DE-DE" => Some("GER"),
        "FRE" | "FR" | "FR-FR" => Some("FRE"),
        "SPA-ES" | "ES" | "ES-ES" => Some("SPA-ES"),
        "SPA-MX" | "ES-MX" | "ES-419" => Some("SPA-MX"),
        "ITA" | "IT" | "IT-IT" => Some("ITA"),
        "POL" | "PL" | "PL-PL" => Some("POL"),
        "POR-BR" | "PT" | "PT-BR" | "PT-PT" => Some("POR-BR"),
        "RUS" | "RU" | "RU-RU" => Some("RUS"),
        "TUR" | "TR" | "TR-TR" => Some("TUR"),
        "JPN" | "JA" | "JA-JP" => Some("JPN"),
        "KOR" | "KO" | "KO-KR" => Some("KOR"),
        "ZHO-CN" | "ZH" | "ZH-CN" | "ZH-HANS" => Some("ZHO-CN"),
        "ZHO-TW" | "ZH-TW" | "ZH-HANT" => Some("ZHO-TW"),
        "ARA" | "AR" => Some("ARA"),
        _ => None,
    }
}

/// Parses the `BSX_UI_DUMP_JSON:<json>` line produced by `bsx-lua-run --dump-ui-json`.
pub fn parse_ui_dump_stdout(stdout: &str) -> std::result::Result<Value, String> {
    let raw_json = stdout
        .lines()
        .rev()
        .find_map(|line| line.trim_start().strip_prefix(UI_DUMP_JSON_PREFIX))
        .map(str::trim)
        .ok_or_else(|| {
            "bsx-lua-run did not emit a BSX_UI_DUMP_JSON line (ensure bsx-lua-run supports --dump-ui-json)".to_string()
        })?;
    if raw_json.is_empty() {
        return Err("BSX_UI_DUMP_JSON payload is empty".to_string());
    }
    let val: Value =
        serde_json::from_str(raw_json).map_err(|e| format!("invalid BSX_UI_DUMP_JSON payload: {e}"))?;
    let Some(obj) = val.as_object() else {
        return Err("BSX_UI_DUMP_JSON payload must be a JSON object".to_string());
    };
    if obj.get("ok").and_then(Value::as_bool) == Some(false) {
        let msg = obj
            .get("error")
            .and_then(Value::as_str)
            .unwrap_or("offline UI dump failed");
        return Err(msg.to_string());
    }
    Ok(val)
}

fn run_ui_dump_with_runner(
    runner: &Path,
    mod_dir: &Path,
    language: Option<&str>,
) -> std::result::Result<Value, (bool, String)> {
    let started = Instant::now();
    let mut cmd = Command::new(runner);
    cmd.arg(mod_dir)
        .arg("--mock-world")
        .arg("--fast")
        .arg("--seconds")
        .arg("0.2")
        .arg("--dump-ui-json");
    if let Some(code) = language.and_then(map_language_for_lua_runner) {
        cmd.arg("--language").arg(code);
    }
    cmd.stdout(Stdio::piped()).stderr(Stdio::piped());
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        const CREATE_NO_WINDOW: u32 = 0x0800_0000;
        cmd.creation_flags(CREATE_NO_WINDOW);
    }
    let mut child = cmd
        .spawn()
        .map_err(|e| (false, format!("failed to launch {}: {e}", runner.display())))?;
    let out_pipe = child.stdout.take();
    let err_pipe = child.stderr.take();
    let out_reader = std::thread::spawn(move || {
        let mut buf = Vec::new();
        if let Some(mut p) = out_pipe {
            let _ = p.read_to_end(&mut buf);
        }
        buf
    });
    let err_reader = std::thread::spawn(move || {
        let mut buf = Vec::new();
        if let Some(mut p) = err_pipe {
            let _ = p.read_to_end(&mut buf);
        }
        buf
    });
    let deadline = Duration::from_secs(15);
    let status = loop {
        match child.try_wait() {
            Ok(Some(s)) => break s,
            Ok(None) => {
                if started.elapsed() >= deadline {
                    let _ = child.kill();
                    let _ = child.wait();
                    return Err((false, "offline UI inspection timed out after 15 seconds".to_string()));
                }
                std::thread::sleep(Duration::from_millis(20));
            }
            Err(e) => return Err((false, format!("error waiting for {}: {e}", runner.display()))),
        }
    };
    let exit_code = status.code().unwrap_or(-1);
    let stdout_raw = out_reader.join().unwrap_or_default();
    let stderr_raw = err_reader.join().unwrap_or_default();
    let stdout = String::from_utf8_lossy(&stdout_raw);
    let stderr = String::from_utf8_lossy(&stderr_raw);

    if exit_code == -1073741515 {
        return Err((
            false,
            "bsx-lua-run.exe failed to start (0xC0000135: missing Visual C++ runtime DLL). Install Microsoft Visual C++ 2015-2022 x64 Redistributable.".to_string(),
        ));
    }
    match parse_ui_dump_stdout(&stdout) {
        Ok(val) => Ok(val),
        Err(parse_err) => {
            let detail = stderr.trim();
            let unsupported_flag = exit_code == 2 || detail.contains("usage: bsx-lua-run");
            let msg = if !detail.is_empty() {
                format!("{parse_err} [{}] (exit {exit_code}): {detail}", runner.display())
            } else if !status.success() {
                format!("{parse_err} [{}] (exit {exit_code})", runner.display())
            } else {
                format!("{parse_err} [{}]", runner.display())
            };
            Err((unsupported_flag, msg))
        }
    }
}

/// Runs `bsx-lua-run.exe <mod_dir> --mock-world --fast --seconds 0.2 --dump-ui-json [--language <lang>]`
/// with a 15-second timeout and returns the parsed `BSX_UI_DUMP_JSON:` snapshot.
/// Automatically skips older `bsx-lua-run.exe` binaries that do not accept `--dump-ui-json`.
pub fn inspect_mod_ui_offline(
    mod_dir: &Path,
    sdk_dir: Option<&Path>,
    language: Option<&str>,
) -> std::result::Result<Value, String> {
    if !mod_dir.is_dir() {
        return Err(format!("mod folder does not exist: {}", mod_dir.display()));
    }
    if !mod_dir.join("script.json").is_file() {
        return Err(format!("mod folder has no script.json: {}", mod_dir.display()));
    }
    let runners = find_lua_runner_candidates(sdk_dir);
    if runners.is_empty() {
        return Err(
            "bsx-lua-run.exe not found (set the CDAL SDK folder in Settings or build bsx_lua_run)".to_string(),
        );
    }
    let mut last_err = String::new();
    for runner in runners {
        match run_ui_dump_with_runner(&runner, mod_dir, language) {
            Ok(val) => return Ok(val),
            Err((true, msg)) => {
                last_err = msg;
                continue;
            }
            Err((false, msg)) => return Err(msg),
        }
    }
    Err(last_err)
}

pub const MAX_UI_ASSET_BYTES: usize = 8 * 1024 * 1024;
pub const MAX_UI_ASSETS_LIST: usize = 64;
pub const OVERLAY_SNAP_JSON_PREFIX: &str = "BSX_OVERLAY_SNAP_JSON:";

const BASE64_TABLE: &[u8; 64] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

/// Standard RFC 4648 base64 encoder with `=` padding and no line breaks.
pub fn encode_base64(input: &[u8]) -> String {
    if input.is_empty() {
        return String::new();
    }
    let mut out = String::with_capacity(input.len().div_ceil(3) * 4);
    for chunk in input.chunks(3) {
        let b0 = chunk[0] as u32;
        let b1 = chunk.get(1).copied().unwrap_or(0) as u32;
        let b2 = chunk.get(2).copied().unwrap_or(0) as u32;
        let n = (b0 << 16) | (b1 << 8) | b2;
        out.push(BASE64_TABLE[((n >> 18) & 0x3F) as usize] as char);
        out.push(BASE64_TABLE[((n >> 12) & 0x3F) as usize] as char);
        out.push(if chunk.len() > 1 {
            BASE64_TABLE[((n >> 6) & 0x3F) as usize] as char
        } else {
            '='
        });
        out.push(if chunk.len() > 2 {
            BASE64_TABLE[(n & 0x3F) as usize] as char
        } else {
            '='
        });
    }
    out
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq, Eq)]
pub struct UiAssetEntry {
    pub rel_path: String,
    pub name: String,
    pub size_bytes: u64,
    pub mime: String,
    pub data_url: String,
}

#[derive(Debug, Clone)]
enum UiAssetScopeKind {
    Skin { owner: String },
    Mod,
}

fn image_mime_for_ext(ext_lower: &str) -> Option<&'static str> {
    match ext_lower {
        "png" => Some("image/png"),
        "jpg" | "jpeg" => Some("image/jpeg"),
        "bmp" => Some("image/bmp"),
        "webp" => Some("image/webp"),
        _ => None,
    }
}

fn detect_image_magic(bytes: &[u8]) -> Option<&'static str> {
    if bytes.len() >= 8 && bytes[..8] == [0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A] {
        return Some("image/png");
    }
    if bytes.len() >= 3 && bytes[..3] == [0xFF, 0xD8, 0xFF] {
        return Some("image/jpeg");
    }
    if bytes.len() >= 14 && &bytes[..2] == b"BM" {
        return Some("image/bmp");
    }
    if bytes.len() >= 12 && &bytes[..4] == b"RIFF" && &bytes[8..12] == b"WEBP" {
        return Some("image/webp");
    }
    None
}

fn validate_image_bytes_for_ext(ext_lower: &str, bytes: &[u8]) -> std::result::Result<&'static str, String> {
    let expected_mime = image_mime_for_ext(ext_lower).ok_or_else(|| {
        format!(
            "unsupported image extension '.{ext_lower}' (allowed: .png, .jpg, .jpeg, .bmp, .webp)"
        )
    })?;
    if bytes.is_empty() {
        return Err("image file is empty".to_string());
    }
    if bytes.len() > MAX_UI_ASSET_BYTES {
        return Err(format!(
            "image exceeds {} MiB limit ({} bytes)",
            MAX_UI_ASSET_BYTES / (1024 * 1024),
            bytes.len()
        ));
    }
    let detected = detect_image_magic(bytes).ok_or_else(|| {
        format!("file header bytes are not a valid PNG, JPEG, BMP, or WebP image for '.{ext_lower}'")
    })?;
    if detected != expected_mime {
        return Err(format!(
            "image extension '.{ext_lower}' ({expected_mime}) does not match file header bytes ({detected})"
        ));
    }
    Ok(expected_mime)
}

fn is_windows_reserved_name(stem: &str) -> bool {
    let base = stem.split('.').next().unwrap_or(stem);
    matches!(
        base.to_ascii_uppercase().as_str(),
        "CON"
            | "PRN"
            | "AUX"
            | "NUL"
            | "COM1"
            | "COM2"
            | "COM3"
            | "COM4"
            | "COM5"
            | "COM6"
            | "COM7"
            | "COM8"
            | "COM9"
            | "LPT1"
            | "LPT2"
            | "LPT3"
            | "LPT4"
            | "LPT5"
            | "LPT6"
            | "LPT7"
            | "LPT8"
            | "LPT9"
    )
}

pub fn valid_ui_asset_filename(name: &str) -> bool {
    if name.is_empty() || name.len() > 128 {
        return false;
    }
    if name.starts_with('.') || name.ends_with('.') || name.contains("..") {
        return false;
    }
    if !name
        .bytes()
        .all(|b| b.is_ascii_alphanumeric() || matches!(b, b'_' | b'.' | b'-'))
    {
        return false;
    }
    let Some((stem, ext)) = name.rsplit_once('.') else {
        return false;
    };
    if stem.is_empty() || is_windows_reserved_name(stem) {
        return false;
    }
    image_mime_for_ext(&ext.to_ascii_lowercase()).is_some()
}

fn sanitize_asset_stem(raw_stem: &str) -> String {
    let mut out = String::with_capacity(raw_stem.len().min(80));
    let mut prev_dot = false;
    for ch in raw_stem.chars() {
        let mapped = if ch.is_ascii_alphanumeric() || matches!(ch, '_' | '-') {
            prev_dot = false;
            ch
        } else if ch == '.' {
            if prev_dot {
                '_'
            } else {
                prev_dot = true;
                '.'
            }
        } else {
            prev_dot = false;
            '_'
        };
        out.push(mapped);
        if out.len() >= 80 {
            break;
        }
    }
    let trimmed = out.trim_matches(|c| c == '.' || c == '_');
    let mut clean = if trimmed.is_empty() {
        "asset".to_string()
    } else {
        trimmed.to_string()
    };
    while clean.contains("..") {
        clean = clean.replace("..", "_");
    }
    let clean = clean.trim_matches(|c| c == '.' || c == '_').to_string();
    if clean.is_empty() {
        "asset".to_string()
    } else if is_windows_reserved_name(&clean) {
        format!("img_{clean}")
    } else {
        clean
    }
}

fn resolve_ui_asset_dir(
    scope: &str,
    game_dir: Option<&Path>,
    owner: Option<&str>,
    mod_dir: Option<&Path>,
    require_mod_root_exists: bool,
) -> std::result::Result<(UiAssetScopeKind, PathBuf), String> {
    match scope.trim().to_ascii_lowercase().as_str() {
        "skin" => {
            let game = game_dir
                .filter(|p| !p.as_os_str().is_empty())
                .ok_or_else(|| "game folder is required for 'skin' asset scope".to_string())?;
            let owner = owner
                .map(str::trim)
                .filter(|s| !s.is_empty())
                .ok_or_else(|| "skin owner is required for 'skin' asset scope".to_string())?;
            if !valid_ui_skin_owner(owner) {
                return Err(format!(
                    "invalid skin owner {owner:?}: must be 1..63 ASCII characters [A-Za-z0-9_.-] without '..' or path separators"
                ));
            }
            let skins_dir = ui_skins_dir(game)?;
            let assets_root = skins_dir.join("assets");
            if is_symlink_or_junction(&assets_root) {
                return Err(format!("{} is a symlink or junction", assets_root.display()));
            }
            let owner_dir = assets_root.join(owner);
            if is_symlink_or_junction(&owner_dir) {
                return Err(format!("{} is a symlink or junction", owner_dir.display()));
            }
            Ok((
                UiAssetScopeKind::Skin {
                    owner: owner.to_string(),
                },
                owner_dir,
            ))
        }
        "mod" => {
            let mod_root = mod_dir
                .filter(|p| !p.as_os_str().is_empty())
                .ok_or_else(|| "mod folder is required for 'mod' asset scope".to_string())?;
            if is_symlink_or_junction(mod_root) {
                return Err(format!("{} is a symlink or junction", mod_root.display()));
            }
            if require_mod_root_exists && !mod_root.is_dir() {
                return Err(format!("mod folder does not exist: {}", mod_root.display()));
            }
            let assets_dir = mod_root.join("assets");
            if is_symlink_or_junction(&assets_dir) {
                return Err(format!("{} is a symlink or junction", assets_dir.display()));
            }
            Ok((UiAssetScopeKind::Mod, assets_dir))
        }
        other => Err(format!(
            "invalid asset scope {other:?}: expected \"skin\" or \"mod\""
        )),
    }
}

fn format_ui_asset_rel_path(kind: &UiAssetScopeKind, file_name: &str) -> String {
    match kind {
        UiAssetScopeKind::Skin { .. } => file_name.to_string(),
        UiAssetScopeKind::Mod => format!("assets/{file_name}"),
    }
}

fn parse_ui_asset_rel_path(kind: &UiAssetScopeKind, rel_path: &str) -> std::result::Result<String, String> {
    let trimmed = rel_path.trim();
    if trimmed.is_empty() {
        return Err("asset path must not be empty".to_string());
    }
    if trimmed.starts_with('/')
        || trimmed.starts_with('\\')
        || trimmed.contains('\\')
        || trimmed.contains(':')
        || trimmed.contains("..")
        || trimmed.bytes().any(|b| b < 0x20 || b == 0x7F)
    {
        return Err(format!("unsafe asset path {rel_path:?}"));
    }
    let file_name = match kind {
        UiAssetScopeKind::Mod => trimmed.strip_prefix("assets/").unwrap_or(trimmed),
        UiAssetScopeKind::Skin { owner } => {
            let prefix = format!("assets/{owner}/");
            trimmed.strip_prefix(&prefix).unwrap_or(trimmed)
        }
    };
    if file_name.contains('/') || !valid_ui_asset_filename(file_name) {
        return Err(format!(
            "invalid asset filename {rel_path:?}: must be a safe image filename [A-Za-z0-9_.-] with .png/.jpg/.jpeg/.bmp/.webp extension"
        ));
    }
    Ok(file_name.to_string())
}

fn make_image_data_url(mime: &str, bytes: &[u8]) -> String {
    format!("data:{mime};base64,{}", encode_base64(bytes))
}

/// Imports an image file (`.png`, `.jpg`, `.jpeg`, `.bmp`, `.webp`, <= 8 MiB, verified magic bytes)
/// into either `<game_bin64>/BSX/ui_skins/assets/<owner>/` (`"skin"` scope) or
/// `<mod_folder>/assets/` (`"mod"` scope) with sanitized filename and deduplication.
pub fn import_ui_asset(
    scope: &str,
    game_dir: Option<&Path>,
    owner: Option<&str>,
    mod_dir: Option<&Path>,
    source_file: &Path,
) -> std::result::Result<UiAssetEntry, String> {
    use std::sync::atomic::{AtomicU64, Ordering};
    static ASSET_TMP_SEQ: AtomicU64 = AtomicU64::new(1);

    if source_file.as_os_str().is_empty() {
        return Err("source image file path is required".to_string());
    }
    if is_symlink_or_junction(source_file) {
        return Err(format!(
            "refusing to import symlink or junction {}",
            source_file.display()
        ));
    }
    let meta = fs::symlink_metadata(source_file)
        .map_err(|e| format!("could not inspect {}: {e}", source_file.display()))?;
    if !meta.is_file() {
        return Err(format!("{} is not a regular file", source_file.display()));
    }
    if meta.len() == 0 {
        return Err(format!("{} is empty", source_file.display()));
    }
    if meta.len() > MAX_UI_ASSET_BYTES as u64 {
        return Err(format!(
            "{} exceeds {} MiB limit ({} bytes)",
            source_file.display(),
            MAX_UI_ASSET_BYTES / (1024 * 1024),
            meta.len()
        ));
    }

    let raw_ext = source_file
        .extension()
        .and_then(|e| e.to_str())
        .map(|s| s.to_ascii_lowercase())
        .unwrap_or_default();
    if image_mime_for_ext(&raw_ext).is_none() {
        return Err(format!(
            "unsupported image extension '.{raw_ext}' (allowed: .png, .jpg, .jpeg, .bmp, .webp)"
        ));
    }

    let bytes = fs::read(source_file)
        .map_err(|e| format!("could not read {}: {e}", source_file.display()))?;
    let mime = validate_image_bytes_for_ext(&raw_ext, &bytes)?;

    let (kind, assets_dir) = resolve_ui_asset_dir(scope, game_dir, owner, mod_dir, true)?;
    fs::create_dir_all(&assets_dir)
        .map_err(|e| format!("could not create {}: {e}", assets_dir.display()))?;
    if is_symlink_or_junction(&assets_dir) {
        return Err(format!(
            "refusing to write through symlink or junction at {}",
            assets_dir.display()
        ));
    }

    let raw_stem = source_file
        .file_stem()
        .and_then(|s| s.to_str())
        .unwrap_or("asset");
    let stem = sanitize_asset_stem(raw_stem);
    let mut file_name = format!("{stem}.{raw_ext}");
    if assets_dir.join(&file_name).exists() || is_symlink_or_junction(&assets_dir.join(&file_name)) {
        let mut chosen = None;
        for idx in 2..=9999u32 {
            let cand = format!("{stem}_{idx}.{raw_ext}");
            let p = assets_dir.join(&cand);
            if !p.exists() && !is_symlink_or_junction(&p) {
                chosen = Some(cand);
                break;
            }
        }
        file_name = chosen.ok_or_else(|| "could not choose unique asset filename".to_string())?;
    }
    if !valid_ui_asset_filename(&file_name) {
        return Err(format!("sanitized asset filename {file_name:?} is invalid"));
    }

    let dst = assets_dir.join(&file_name);
    if is_symlink_or_junction(&dst) {
        return Err(format!(
            "refusing to overwrite symlink or junction at {}",
            dst.display()
        ));
    }
    let seq = ASSET_TMP_SEQ.fetch_add(1, Ordering::Relaxed);
    let tmp = assets_dir.join(format!(".asset.{}.{seq}.tmp", std::process::id()));
    fs::write(&tmp, &bytes)
        .map_err(|e| format!("could not write temporary asset {}: {e}", tmp.display()))?;
    if let Err(e) = fs::rename(&tmp, &dst) {
        let _ = fs::remove_file(&tmp);
        return Err(format!("could not save asset to {}: {e}", dst.display()));
    }

    Ok(UiAssetEntry {
        rel_path: format_ui_asset_rel_path(&kind, &file_name),
        name: file_name,
        size_bytes: bytes.len() as u64,
        mime: mime.to_string(),
        data_url: make_image_data_url(mime, &bytes),
    })
}

/// Lists up to 64 valid image assets in the confined `"skin"` or `"mod"` asset directory,
/// returning metadata and base64 `data_url` payloads for thumbnail/canvas rendering.
pub fn list_ui_assets(
    scope: &str,
    game_dir: Option<&Path>,
    owner: Option<&str>,
    mod_dir: Option<&Path>,
) -> std::result::Result<Vec<UiAssetEntry>, String> {
    let (kind, assets_dir) = resolve_ui_asset_dir(scope, game_dir, owner, mod_dir, false)?;
    if !assets_dir.is_dir() {
        return Ok(Vec::new());
    }
    let mut names: Vec<String> = Vec::new();
    let rd = fs::read_dir(&assets_dir)
        .map_err(|e| format!("could not read {}: {e}", assets_dir.display()))?;
    for entry in rd.flatten() {
        let p = entry.path();
        if is_symlink_or_junction(&p) {
            continue;
        }
        let Ok(meta) = fs::symlink_metadata(&p) else {
            continue;
        };
        if !meta.is_file() || meta.len() == 0 || meta.len() > MAX_UI_ASSET_BYTES as u64 {
            continue;
        }
        let Some(name) = entry.file_name().to_str().map(str::to_string) else {
            continue;
        };
        if valid_ui_asset_filename(&name) {
            names.push(name);
        }
    }
    names.sort_by(|a, b| {
        a.to_ascii_lowercase()
            .cmp(&b.to_ascii_lowercase())
            .then_with(|| a.cmp(b))
    });

    let mut out = Vec::new();
    for name in names {
        if out.len() >= MAX_UI_ASSETS_LIST {
            break;
        }
        let p = assets_dir.join(&name);
        if is_symlink_or_junction(&p) {
            continue;
        }
        let Ok(bytes) = fs::read(&p) else {
            continue;
        };
        let ext = name
            .rsplit_once('.')
            .map(|(_, e)| e.to_ascii_lowercase())
            .unwrap_or_default();
        let Ok(mime) = validate_image_bytes_for_ext(&ext, &bytes) else {
            continue;
        };
        out.push(UiAssetEntry {
            rel_path: format_ui_asset_rel_path(&kind, &name),
            name,
            size_bytes: bytes.len() as u64,
            mime: mime.to_string(),
            data_url: make_image_data_url(mime, &bytes),
        });
    }
    Ok(out)
}

/// Reads a single confined UI asset and returns its `data:<mime>;base64,...` data URL.
pub fn read_ui_asset_data_url(
    scope: &str,
    game_dir: Option<&Path>,
    owner: Option<&str>,
    mod_dir: Option<&Path>,
    rel_path: &str,
) -> std::result::Result<String, String> {
    let (kind, assets_dir) = resolve_ui_asset_dir(scope, game_dir, owner, mod_dir, false)?;
    let file_name = parse_ui_asset_rel_path(&kind, rel_path)?;
    let path = assets_dir.join(&file_name);
    if is_symlink_or_junction(&path) {
        return Err(format!("{} is a symlink or junction", path.display()));
    }
    let meta = fs::symlink_metadata(&path)
        .map_err(|_| format!("asset not found: {rel_path}"))?;
    if !meta.is_file() {
        return Err(format!("{} is not a regular file", path.display()));
    }
    if meta.len() == 0 || meta.len() > MAX_UI_ASSET_BYTES as u64 {
        return Err(format!(
            "{} size {} is out of bounds (1..={} bytes)",
            path.display(),
            meta.len(),
            MAX_UI_ASSET_BYTES
        ));
    }
    let bytes = fs::read(&path).map_err(|e| format!("could not read {}: {e}", path.display()))?;
    let ext = file_name
        .rsplit_once('.')
        .map(|(_, e)| e.to_ascii_lowercase())
        .unwrap_or_default();
    let mime = validate_image_bytes_for_ext(&ext, &bytes)?;
    Ok(make_image_data_url(mime, &bytes))
}

/// Deletes a single confined UI asset file, returning `true` if a file was removed.
pub fn delete_ui_asset(
    scope: &str,
    game_dir: Option<&Path>,
    owner: Option<&str>,
    mod_dir: Option<&Path>,
    rel_path: &str,
) -> std::result::Result<bool, String> {
    let (kind, assets_dir) = resolve_ui_asset_dir(scope, game_dir, owner, mod_dir, false)?;
    let file_name = parse_ui_asset_rel_path(&kind, rel_path)?;
    let path = assets_dir.join(&file_name);
    if is_symlink_or_junction(&path) {
        return Err(format!("refusing to delete symlink or junction {}", path.display()));
    }
    if !path.exists() {
        return Ok(false);
    }
    let meta = fs::symlink_metadata(&path)
        .map_err(|e| format!("could not inspect {}: {e}", path.display()))?;
    if !meta.is_file() {
        return Err(format!("{} is not a regular file", path.display()));
    }
    fs::remove_file(&path).map_err(|e| format!("could not delete {}: {e}", path.display()))?;
    Ok(true)
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct OverlaySnapshotRequest {
    pub owner: String,
    pub mode: String,
    pub panels_json: String,
    #[serde(default)]
    pub skin_json: Option<String>,
    #[serde(default)]
    pub custom_ui_json: Option<String>,
    #[serde(default)]
    pub active_panel_id: Option<u64>,
    #[serde(default)]
    pub game_dir: Option<String>,
    #[serde(default)]
    pub mod_dir: Option<String>,
    #[serde(default)]
    pub sdk_dir: Option<String>,
    #[serde(default)]
    pub theme: Option<String>,
    #[serde(default)]
    pub ui_scale: Option<u32>,
    #[serde(default)]
    pub design: Option<Value>,
    pub width: u32,
    pub height: u32,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
pub struct OverlaySnapshotResult {
    pub ok: bool,
    pub width: u32,
    pub height: u32,
    pub window_rect: [f32; 4],
    pub png_data_url: String,
    pub layout: Value,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub error: Option<String>,
}

/// Locates `bsx-overlay-snap.exe` candidates in Companion-first priority order.
pub fn find_overlay_snap_candidates(sdk: Option<&Path>) -> Vec<PathBuf> {
    let exe_name = if cfg!(windows) {
        "bsx-overlay-snap.exe"
    } else {
        "bsx-overlay-snap"
    };
    let mut raw: Vec<PathBuf> = Vec::new();
    if let Ok(exe) = std::env::current_exe() {
        if let Some(dir) = exe.parent() {
            raw.push(dir.join("resources").join("bsx").join("bin").join(exe_name));
            raw.push(dir.join(exe_name));
            raw.push(dir.join("bsx").join("bin").join(exe_name));
            for anc in dir.ancestors().take(7) {
                raw.push(
                    anc.join("build")
                        .join("bsx")
                        .join("overlay")
                        .join("Release")
                        .join(exe_name),
                );
                raw.push(
                    anc.join("build")
                        .join("bsx")
                        .join("overlay")
                        .join("Debug")
                        .join(exe_name),
                );
                raw.push(anc.join("bsx").join("bin").join(exe_name));
            }
        }
    }
    #[cfg(debug_assertions)]
    {
        let repo_root = PathBuf::from(env!("CARGO_MANIFEST_DIR")).join("../..");
        raw.push(
            repo_root
                .join("build")
                .join("bsx")
                .join("overlay")
                .join("Release")
                .join(exe_name),
        );
        raw.push(
            repo_root
                .join("build")
                .join("bsx")
                .join("overlay")
                .join("Debug")
                .join(exe_name),
        );
    }
    if let Some(s) = sdk {
        raw.push(s.join("bsx").join("bin").join(exe_name));
        raw.push(
            s.join("build")
                .join("bsx")
                .join("overlay")
                .join("Release")
                .join(exe_name),
        );
        raw.push(
            s.join("build")
                .join("bsx")
                .join("overlay")
                .join("Debug")
                .join(exe_name),
        );
        raw.push(s.join("tools").join(exe_name));
    }
    if let Ok(cwd) = std::env::current_dir() {
        for anc in cwd.ancestors().take(7) {
            raw.push(
                anc.join("build")
                    .join("bsx")
                    .join("overlay")
                    .join("Release")
                    .join(exe_name),
            );
            raw.push(
                anc.join("build")
                    .join("bsx")
                    .join("overlay")
                    .join("Debug")
                    .join(exe_name),
            );
            raw.push(anc.join("bsx").join("bin").join(exe_name));
        }
    }
    if let Ok(path_var) = std::env::var("PATH") {
        for dir in std::env::split_paths(&path_var) {
            raw.push(dir.join(exe_name));
        }
    }
    let mut seen: BTreeSet<String> = BTreeSet::new();
    let mut out: Vec<PathBuf> = Vec::new();
    for p in raw {
        if !p.is_file() {
            continue;
        }
        let canon = fs::canonicalize(&p).unwrap_or_else(|_| p.clone());
        let key = if cfg!(windows) {
            canon.to_string_lossy().to_ascii_lowercase()
        } else {
            canon.to_string_lossy().into_owned()
        };
        if seen.insert(key) {
            out.push(p);
        }
    }
    out
}

pub fn find_overlay_snap(sdk: Option<&Path>) -> Option<PathBuf> {
    find_overlay_snap_candidates(sdk).into_iter().next()
}

struct TempDirGuard(PathBuf);

impl Drop for TempDirGuard {
    fn drop(&mut self) {
        let _ = fs::remove_dir_all(&self.0);
    }
}

fn normalize_overlay_snap_theme(raw: &str) -> Option<&'static str> {
    let low = raw.trim().to_ascii_lowercase().replace('-', "_");
    match low.as_str() {
        "crimson_dark" | "cdal_dark" | "dark" | "crimson" => Some("crimson_dark"),
        "obsidian_gold" | "obsidian" | "gold" | "gilded" => Some("obsidian_gold"),
        "slate_neutral" | "slate" | "slate_flat" | "neutral" => Some("slate_neutral"),
        "high_contrast" | "contrast" | "highcontrast" => Some("high_contrast"),
        _ => None,
    }
}

/// Physical pixels and BSX preferences for every native Designer canvas.
/// The draggable hub's [Window] dimensions are never a display resolution.
#[derive(Debug, Serialize)]
pub struct DesignerDisplay {
    pub width: u32,
    pub height: u32,
    pub dpi: u32,
    pub scale: u32,
    pub theme: &'static str,
    pub alpha: u32,
    pub source: &'static str,
}

fn display_file(path: &Path, limit: u64) -> String {
    let mut bytes = Vec::new();
    if let Ok(file) = fs::File::open(path) {
        if file.take(limit).read_to_end(&mut bytes).is_ok() {
            return String::from_utf8_lossy(&bytes).into_owned();
        }
    }
    String::new()
}

fn preview_size((w, h, dpi): &(u32, u32, u32)) -> bool {
    (320..=7680).contains(w) && (240..=4320).contains(h) && (48..=480).contains(dpi)
}

// Older Detached builds already recorded their first successful presentation.
// Only accept that specific record, never an arbitrary size from the log.
fn logged_viewport(log: &str) -> Option<(u32, u32, u32)> {
    log.lines().rev().find_map(|line| {
        let (_, fields) = line.split_once("[BSX.Overlay] Overlay detached first present: ")?;
        let value = |key| fields.split_ascii_whitespace().find_map(|v| v.strip_prefix(key));
        if value("hr=")? != "0x00000000" { return None; }
        let (w, h) = value("swap=")?.split_once('x')?;
        Some((w.parse().ok()?, h.parse().ok()?, value("dpi=")?.parse().ok()?)).filter(preview_size)
    })
}

fn overlay_theme(ini: &str) -> Option<&'static str> {
    read_ini_value(ini, "Overlay", "Theme").as_deref().and_then(normalize_overlay_snap_theme)
}

/// Refresh only the overlay preference. Do not rescan the log or query the
/// desktop on a timer. An absent/partial INI is not a request to reset the UI.
pub fn designer_theme(game: &Path) -> Option<&'static str> {
    let path = doctor::normalize_game_path(game).join("BSX/plugins/BSX.Overlay.dll.ini");
    overlay_theme(&display_file(&path, 256 * 1024))
}

pub fn designer_display(game: Option<&Path>, monitor: Option<(u32, u32, u32)>) -> DesignerDisplay {
    let bsx = game.map(doctor::normalize_game_path).map(|p| p.join("BSX"));
    let read = |file: &str, max| bsx.as_ref().map(|root| display_file(&root.join(file), max)).unwrap_or_default();
    let ini = read("plugins/BSX.Overlay.dll.ini", 256 * 1024);
    let setting = |key| read_ini_value(&ini, "Overlay", key);
    let hud = read("plugins/BSX.Overlay.hud.ini", 1024 * 1024);
    let pixel = |key| read_ini_value(&hud, "Viewport", key)?.parse::<u32>().ok();
    let viewport = pixel("Width").zip(pixel("Height")).zip(pixel("Dpi"))
        .map(|((w, h), dpi)| (w, h, dpi)).filter(preview_size)
        .or_else(|| logged_viewport(&read("bsx.log", 2 * 1024 * 1024)));
    let ((width, height, dpi), source) = if let Some(size) = viewport {
        (size, "game")
    } else if let Some(size) = monitor.filter(preview_size) {
        (size, "monitor")
    } else {
        ((1920, 1080, 96), "default")
    };
    // Match BSX parse_ui_scale. Missing defaults to 100. Auto (including
    // invalid or out-of-range values) is resolved by the renderer using DPI.
    let scale = setting("UiScale").map_or(100, |text| {
        text.parse().ok().filter(|n| (85..=175).contains(n)).unwrap_or(0)
    });
    let theme = overlay_theme(&ini).unwrap_or("crimson_dark");
    let alpha = setting("OverlayAlpha").and_then(|v| v.parse().ok()).filter(|n| (50..=100).contains(n)).unwrap_or(96);
    DesignerDisplay { width, height, dpi, scale, theme, alpha, source }
}

/// Parses the `BSX_OVERLAY_SNAP_JSON:<json>` stdout line emitted by `bsx-overlay-snap`.
struct SnapMetadata {
    ok: bool,
    width: u32,
    height: u32,
    rect: [f32; 4],
    error: Option<String>,
    layout: Value,
}

fn parse_overlay_snap_stdout(stdout: &str) -> std::result::Result<SnapMetadata, String> {
    let raw_json = stdout
        .lines()
        .rev()
        .find_map(|line| line.trim_start().strip_prefix(OVERLAY_SNAP_JSON_PREFIX))
        .map(str::trim)
        .ok_or_else(|| {
            "bsx-overlay-snap did not emit a BSX_OVERLAY_SNAP_JSON line".to_string()
        })?;
    if raw_json.is_empty() {
        return Err("BSX_OVERLAY_SNAP_JSON payload is empty".to_string());
    }
    let val: Value = serde_json::from_str(raw_json)
        .map_err(|e| format!("invalid BSX_OVERLAY_SNAP_JSON payload: {e}"))?;
    let Some(obj) = val.as_object() else {
        return Err("BSX_OVERLAY_SNAP_JSON payload must be a JSON object".to_string());
    };
    let ok = obj.get("ok").and_then(Value::as_bool).unwrap_or(false);
    let width = obj.get("width").and_then(Value::as_u64).unwrap_or(0) as u32;
    let height = obj.get("height").and_then(Value::as_u64).unwrap_or(0) as u32;
    let mut rect = [0.0f32; 4];
    if let Some(arr) = obj.get("window_rect").and_then(Value::as_array) {
        for (i, slot) in rect.iter_mut().enumerate() {
            if let Some(n) = arr.get(i).and_then(Value::as_f64) {
                if n.is_finite() {
                    *slot = n as f32;
                }
            }
        }
    }
    let error = obj
        .get("error")
        .and_then(Value::as_str)
        .map(str::trim)
        .filter(|s| !s.is_empty())
        .map(ToString::to_string);
    let layout = val.get("layout").cloned().unwrap_or(Value::Null);
    Ok(SnapMetadata { ok, width, height, rect, error, layout })
}

/// Renders a 100% native BSX.Overlay snapshot via `bsx-overlay-snap.exe` in a temporary directory
/// (cleaned up automatically via RAII drop guard) with `CREATE_NO_WINDOW` and a 10s timeout.
pub fn render_overlay_snapshot(
    req: &OverlaySnapshotRequest,
) -> std::result::Result<OverlaySnapshotResult, String> {
    use std::sync::atomic::{AtomicU64, Ordering};
    static SNAP_SEQ: AtomicU64 = AtomicU64::new(1);

    const MAX_PANELS_JSON_BYTES: usize = 2 * 1024 * 1024;
    const MAX_CUSTOM_UI_JSON_BYTES: usize = 512 * 1024;
    const MAX_SNAPSHOT_PNG_BYTES: usize = 16 * 1024 * 1024;

    let mode = match req.mode.trim().to_ascii_lowercase().as_str() {
        "" | "hub" => "hub",
        "solo" => "solo",
        "custom" => "custom",
        other => {
            return Err(format!(
                "invalid snapshot mode {other:?}: expected \"hub\", \"solo\", or \"custom\""
            ));
        }
    };
    let owner = req.owner.trim();
    if !owner.is_empty() && !valid_ui_skin_owner(owner) {
        return Err(format!(
            "invalid owner {owner:?}: must be 1..63 ASCII characters [A-Za-z0-9_.-] without '..' or path separators"
        ));
    }
    if req.panels_json.len() > MAX_PANELS_JSON_BYTES {
        return Err("panels_json exceeds 2 MiB limit".to_string());
    }
    if let Some(ref skin) = req.skin_json {
        if skin.len() > MAX_UI_SKIN_JSON_BYTES {
            return Err("skin_json exceeds 64 KiB limit".to_string());
        }
    }
    if let Some(ref cui) = req.custom_ui_json {
        if cui.len() > MAX_CUSTOM_UI_JSON_BYTES {
            return Err("custom_ui_json exceeds 512 KiB limit".to_string());
        }
    }

    let sdk_path = req
        .sdk_dir
        .as_deref()
        .map(str::trim)
        .filter(|s| !s.is_empty())
        .map(PathBuf::from);
    let snap_bin = find_overlay_snap(sdk_path.as_deref()).ok_or_else(|| {
        "bsx-overlay-snap.exe not found (reinstall CDAL Companion, choose the CDAL SDK folder in Settings, or build bsx_overlay_snap)".to_string()
    })?;

    let width = req.width.clamp(320, 7680);
    let height = req.height.clamp(240, 4320);

    let work_dir = loop {
        let seq = SNAP_SEQ.fetch_add(1, Ordering::Relaxed);
        let path = std::env::temp_dir().join(format!("cdal-overlay-snap-{}-{seq}", std::process::id()));
        match fs::create_dir(&path) {
            Ok(()) => break path,
            Err(e) if e.kind() == std::io::ErrorKind::AlreadyExists => continue,
            Err(e) => return Err(format!("could not create snapshot folder {}: {e}", path.display())),
        }
    };
    let _guard = TempDirGuard(work_dir.clone());

    let panels_path = work_dir.join("panels.json");
    let panels_payload = if req.panels_json.trim().is_empty() {
        r#"{"ok":true,"source":"offline","panels":[]}"#
    } else {
        req.panels_json.as_str()
    };
    fs::write(&panels_path, panels_payload.as_bytes())
        .map_err(|e| format!("could not write temp panels.json: {e}"))?;

    let skin_path = match req.skin_json.as_deref().map(str::trim).filter(|s| !s.is_empty()) {
        Some(skin_text) => {
            let p = work_dir.join("skin.json");
            fs::write(&p, skin_text.as_bytes())
                .map_err(|e| format!("could not write temp skin.json: {e}"))?;
            Some(p)
        }
        None => None,
    };

    let custom_ui_path = match req
        .custom_ui_json
        .as_deref()
        .map(str::trim)
        .filter(|s| !s.is_empty())
    {
        Some(ui_text) => {
            let p = work_dir.join("custom_ui.json");
            fs::write(&p, ui_text.as_bytes())
                .map_err(|e| format!("could not write temp custom_ui.json: {e}"))?;
            Some(p)
        }
        None => None,
    };

    let out_png = work_dir.join("out.png");

    let mut cmd = Command::new(&snap_bin);
    cmd.arg("--panels")
        .arg(&panels_path)
        .arg("--mode")
        .arg(mode)
        .arg("--width")
        .arg(width.to_string())
        .arg("--height")
        .arg(height.to_string())
        .arg("--out")
        .arg(&out_png);

    if !owner.is_empty() {
        cmd.arg("--owner").arg(owner);
    }
    if let Some(ref sp) = skin_path {
        cmd.arg("--skin").arg(sp);
    }
    if let Some(ref cp) = custom_ui_path {
        cmd.arg("--custom-ui").arg(cp);
    }
    if let Some(pid) = req.active_panel_id {
        cmd.arg("--active-panel").arg(pid.to_string());
    }
    if let Some(mod_dir) = req.mod_dir.as_deref().map(str::trim).filter(|s| !s.is_empty()) {
        let p = Path::new(mod_dir);
        if p.is_dir() && !is_symlink_or_junction(p) {
            cmd.arg("--asset-root").arg(p);
        }
    }
    if let Some(game_dir) = req.game_dir.as_deref().map(str::trim).filter(|s| !s.is_empty()) {
        if let Ok(skins_dir) = ui_skins_dir(Path::new(game_dir)) {
            // The renderer also resolves BSX/fonts relative to the skin directory.
            cmd.arg("--skins-dir").arg(&skins_dir);
        }
    }
    if let Some(theme) = req
        .theme
        .as_deref()
        .and_then(normalize_overlay_snap_theme)
    {
        cmd.arg("--theme").arg(theme);
    }
    if let Some(scale) = req.ui_scale {
        let clamped = if scale == 0 { 0 } else { scale.clamp(85, 175) };
        cmd.arg("--ui-scale").arg(clamped.to_string());
    }
    if let Some(design) = &req.design {
        let bytes = serde_json::to_vec(design).map_err(|e| e.to_string())?;
        if !design.is_object() || bytes.len() > 256 * 1024 {
            return Err("Invalid preview inputs or over 256 KiB".into());
        }
        let path = work_dir.join("design.json");
        fs::write(&path, bytes).map_err(|e| e.to_string())?;
        cmd.arg("--design").arg(path);
        if let Some(code) = design.get("language").and_then(Value::as_str) {
            cmd.arg("--language").arg(code);
        }
    }

    cmd.stdout(Stdio::piped()).stderr(Stdio::piped());
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        const CREATE_NO_WINDOW: u32 = 0x0800_0000;
        cmd.creation_flags(CREATE_NO_WINDOW);
    }

    let started = Instant::now();
    let mut child = cmd
        .spawn()
        .map_err(|e| format!("failed to launch {}: {e}", snap_bin.display()))?;
    let out_pipe = child.stdout.take();
    let err_pipe = child.stderr.take();
    let out_reader = std::thread::spawn(move || {
        let mut buf = Vec::new();
        if let Some(mut p) = out_pipe {
            let _ = p.read_to_end(&mut buf);
        }
        buf
    });
    let err_reader = std::thread::spawn(move || {
        let mut buf = Vec::new();
        if let Some(mut p) = err_pipe {
            let _ = p.read_to_end(&mut buf);
        }
        buf
    });

    let deadline = Duration::from_secs(10);
    let status = loop {
        match child.try_wait() {
            Ok(Some(s)) => break s,
            Ok(None) => {
                if started.elapsed() >= deadline {
                    let _ = child.kill();
                    let _ = child.wait();
                    return Err("bsx-overlay-snap timed out after 10 seconds".to_string());
                }
                std::thread::sleep(Duration::from_millis(15));
            }
            Err(e) => return Err(format!("error waiting for {}: {e}", snap_bin.display())),
        }
    };
    let exit_code = status.code().unwrap_or(-1);
    let stdout_raw = out_reader.join().unwrap_or_default();
    let stderr_raw = err_reader.join().unwrap_or_default();
    let stdout = String::from_utf8_lossy(&stdout_raw);
    let stderr = String::from_utf8_lossy(&stderr_raw);

    if exit_code == -1073741515 {
        return Err(
            "bsx-overlay-snap.exe failed to start (0xC0000135: missing Visual C++ runtime DLL). Install Microsoft Visual C++ 2015-2022 x64 Redistributable.".to_string(),
        );
    }

    let SnapMetadata {
        ok, width: out_w, height: out_h, rect: window_rect, error: err_opt, layout
    } = match parse_overlay_snap_stdout(&stdout) {
        Ok(parsed) => parsed,
        Err(parse_err) => {
            let detail = stderr.trim();
            if !detail.is_empty() {
                return Err(format!(
                    "{parse_err} [{}] (exit {exit_code}): {detail}",
                    snap_bin.display()
                ));
            }
            return Err(format!(
                "{parse_err} [{}] (exit {exit_code})",
                snap_bin.display()
            ));
        }
    };

    if !ok || !status.success() {
        let detail = err_opt.or_else(|| {
            let s = stderr.trim();
            (!s.is_empty()).then(|| s.to_string())
        });
        return Ok(OverlaySnapshotResult {
            ok: false,
            width: out_w,
            height: out_h,
            window_rect,
            png_data_url: String::new(),
            layout: Value::Null,
            error: Some(detail.unwrap_or_else(|| {
                format!("bsx-overlay-snap failed with exit code {exit_code}")
            })),
        });
    }

    let png_meta = fs::symlink_metadata(&out_png)
        .map_err(|e| format!("bsx-overlay-snap did not produce PNG output: {e}"))?;
    if !png_meta.is_file() || png_meta.len() == 0 || png_meta.len() > MAX_SNAPSHOT_PNG_BYTES as u64 {
        return Err(format!(
            "bsx-overlay-snap PNG output size {} is invalid",
            png_meta.len()
        ));
    }
    let png_bytes = fs::read(&out_png)
        .map_err(|e| format!("could not read bsx-overlay-snap PNG output: {e}"))?;
    if detect_image_magic(&png_bytes) != Some("image/png") {
        return Err("bsx-overlay-snap output file is not a valid PNG".to_string());
    }

    if out_w != width || out_h != height || png_bytes.len() < 24
        || png_bytes[16..20] != width.to_be_bytes() || png_bytes[20..24] != height.to_be_bytes()
    {
        return Err("Renderer returned a different resolution. Update the preview renderer.".into());
    }
    if req.design.is_some() && layout["version"].as_u64() != Some(1) {
        return Err("The preview renderer is outdated. Install the matching Companion build.".into());
    }
    Ok(OverlaySnapshotResult {
        layout,
        ok: true,
        width: if out_w > 0 { out_w } else { width },
        height: if out_h > 0 { out_h } else { height },
        window_rect,
        png_data_url: make_image_data_url("image/png", &png_bytes),
        error: None,
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    fn temp_dir(label: &str) -> PathBuf {
        let dir = std::env::temp_dir().join(format!("studio-scripter-{label}-{}", std::process::id()));
        let _ = fs::remove_dir_all(&dir);
        fs::create_dir_all(&dir).unwrap();
        dir
    }

    #[test]
    fn rejects_path_traversal_and_reads_writes_safely() {
        let root = temp_dir("paths");
        assert!(write_file(&root, "../evil.lua", "x").is_err());
        assert!(write_file(&root, "/abs/path.lua", "x").is_err());
        assert!(write_file(&root, "C:\\abs.lua", "x").is_err());
        write_file(&root, "sub/helper.lua", "return 42\n").unwrap();
        assert_eq!(read_file(&root, "sub/helper.lua").unwrap(), "return 42\n");
        let files = list_files(&root).unwrap();
        assert_eq!(files, vec!["sub/helper.lua".to_string()]);
        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn sha256_matches_bsx_format_and_ignores_settings_and_data() {
        let dir = temp_dir("sha");
        fs::write(dir.join("script.json"), br#"{"name":"T","version":"1","lua_api":4,"changes":true}"#).unwrap();
        fs::write(dir.join("main.lua"), b"bsx.log('ok')\n").unwrap();
        let h1 = changes_sha256(&dir).unwrap();
        fs::write(dir.join("settings.ini"), b"[Main]\nX=1\n").unwrap();
        fs::create_dir_all(dir.join("data")).unwrap();
        fs::write(dir.join("data/state.txt"), b"saved").unwrap();
        let h2 = changes_sha256(&dir).unwrap();
        assert_eq!(h1, h2);
        // Verify exact byte-for-byte SHA-256 vector independently.
        let mut manual = Sha256::new();
        manual.update(b"BSX changes v1\n");
        manual.update((8u64).to_le_bytes());
        manual.update(b"main.lua");
        manual.update((14u64).to_le_bytes());
        manual.update(b"bsx.log('ok')\n");
        manual.update((11u64).to_le_bytes());
        manual.update(b"script.json");
        let sj = br#"{"name":"T","version":"1","lua_api":4,"changes":true}"#;
        manual.update((sj.len() as u64).to_le_bytes());
        manual.update(sj);
        let expected: String = manual.finalize().iter().map(|b| format!("{b:02x}")).collect();
        assert_eq!(h1, expected);
        let _ = fs::remove_dir_all(&dir);
    }

    #[test]
    fn deploy_and_approve_updates_ini_and_lists_installed() {
        let root = temp_dir("deploy");
        let src = root.join("src_mod");
        let bin64 = root.join("bin64");
        fs::create_dir_all(&src).unwrap();
        fs::create_dir_all(bin64.join("BSX/plugins")).unwrap();
        fs::write(bin64.join("BSX/plugins/BSX.Lua.dll.ini"), "[Lua]\r\nServerCommands=1\r\n").unwrap();
        fs::write(src.join("script.json"), br#"{"name":"My Tweaks","version":"1.0","lua_api":4,"changes":true}"#).unwrap();
        fs::write(src.join("main.lua"), b"bsx.log('hi')\n").unwrap();

        let out = deploy_and_approve(&src, &bin64, Some("my_tweaks")).unwrap();
        assert!(out.approved_changes && !out.approved_native && out.files_copied == 2);
        let installed = list_installed_scripts(&bin64).unwrap();
        assert_eq!(installed.len(), 1);
        assert_eq!(installed[0].id, "my_tweaks");
        assert!(installed[0].approved_changes && !installed[0].needs_approval);
        let ini = fs::read_to_string(bin64.join("BSX/plugins/BSX.Lua.dll.ini")).unwrap();
        assert!(ini.contains("ServerCommands=1"));
        assert!(ini.contains("[Changes.SHA256]"));
        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn oversized_scripts_are_not_approved() {
        let root = temp_dir("oversized");
        let src = root.join("big");
        let bin64 = root.join("bin64");
        let ini = bin64.join("BSX/plugins/BSX.Lua.dll.ini");
        fs::create_dir_all(src.join("lib")).unwrap();
        fs::create_dir_all(bin64.join("BSX/plugins")).unwrap();
        fs::write(src.join("script.json"), br#"{"name":"Big","version":"1.0","lua_api":4,"changes":true}"#).unwrap();
        fs::write(src.join("main.lua"), b"return true").unwrap();
        fs::write(src.join("lib/not-code.lua"), vec![b' '; 262145]).unwrap();
        fs::write(src.join("lib/kit.lua"), vec![b' '; 262145]).unwrap();
        let refused = |e: Error| assert!(["lib/kit.lua", "262145", "262144"].iter().all(|s| e.to_string().contains(s)), "{e}");
        refused(deploy_and_approve(&src, &bin64, Some("big")).unwrap_err());
        assert!(!bin64.join("BSX/scripts/big").exists() && !ini.exists());

        // At the limit it is approved. A file that grew after that is refused, and taking the approval back works.
        fs::write(src.join("lib/kit.lua"), vec![b' '; 262144]).unwrap();
        deploy_and_approve(&src, &bin64, Some("big")).unwrap();
        let before = fs::read_to_string(&ini).unwrap();
        fs::write(bin64.join("BSX/scripts/big/lib/kit.lua"), vec![b' '; 262145]).unwrap();
        refused(set_script_approval(&bin64, "big", true).unwrap_err());
        refused(approve_with_capabilities(&bin64, "big").unwrap_err());
        assert_eq!(fs::read_to_string(&ini).unwrap(), before);
        set_script_approval(&bin64, "big", false).unwrap();
        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn installed_scripts_say_which_version_rules_are_not_met() {
        let bin64 = temp_dir("rules");
        let scripts = bin64.join("BSX/scripts");
        for (id, fields) in [
            ("kit", r#""version":"1.1""#),
            ("app", r#""version":"1","requires":["kit >=1.2","gone"],"optional":["kit >=2","Some Plugin >=1"],"conflicts":["kit <2","gone"]"#),
            ("fine", r#""version":"1","requires":["kit >=1"],"optional":["kit"],"conflicts":["kit >=2"]"#),
        ] {
            fs::create_dir_all(scripts.join(id)).unwrap();
            fs::write(scripts.join(id).join("main.lua"), "bsx.log('x')\n").unwrap();
            fs::write(scripts.join(id).join("script.json"), format!("{{\"name\":\"{id}\",\"lua_api\":4,{fields}}}")).unwrap();
        }
        let notes = |id: &str| {
            let all = list_installed_scripts(&bin64).unwrap();
            all.into_iter().find(|s| s.id == id).unwrap().notes
        };
        assert_eq!(
            notes("app"),
            [
                "Needs kit >=1.2, but version 1.1 is installed.",
                "Needs the script gone, which is missing or turned off.",
                "Is made for kit >=2, but version 1.1 is installed.",
                "Has a known conflict with kit <2, and version 1.1 is installed.",
            ]
        );
        assert!(notes("fine").is_empty() && notes("kit").is_empty());
        let _ = fs::remove_dir_all(&bin64);
    }

    #[test]
    fn lists_clones_examples_and_exports_valid_zip() {
        use std::io::Read;
        let examples = list_gallery_examples(None);
        assert!(!examples.is_empty());
        assert!(examples.iter().any(|e| e.id == "dps_meter"));
        assert!(examples.iter().any(|e| e.id == "godmode_sandbox"));

        let root = temp_dir("export-zip");
        let work = root.join("work");
        fs::create_dir_all(&work).unwrap();
        let changes_ex = examples.iter().find(|e| e.changes).expect("at least one changes example");
        let created = clone_gallery_example(None, &changes_ex.id, &work, "My Test Tweaks", "AuthorX").unwrap();
        let mod_dir = PathBuf::from(&created.folder);
        assert!(mod_dir.join("script.json").is_file());
        let sj: Value = serde_json::from_str(&fs::read_to_string(mod_dir.join("script.json")).unwrap()).unwrap();
        assert_eq!(sj["name"], "My Test Tweaks");
        assert_eq!(sj["author"], "AuthorX");

        // Ensure data/ is excluded and INSTALL.txt is packed
        fs::create_dir_all(mod_dir.join("data")).unwrap();
        fs::write(mod_dir.join("data/secret.json"), b"{}").unwrap();
        let zip_path = root.join("release.zip");
        let cat = Catalog::embedded().unwrap();
        let exp = export_mod_zip(&cat, &mod_dir, &zip_path).unwrap();
        assert!(exp.files_packed >= 3 && exp.bytes > 100);
        let raw = fs::read(&zip_path).unwrap();
        assert!(raw.starts_with(b"PK\x03\x04"));
        // Verify EOCD at tail and local header inflation of script.json
        assert!(raw.windows(4).any(|w| w == b"PK\x05\x06"));
        let name_len = u16::from_le_bytes([raw[26], raw[27]]) as usize;
        let extra_len = u16::from_le_bytes([raw[28], raw[29]]) as usize;
        let comp_size = u32::from_le_bytes([raw[18], raw[19], raw[20], raw[21]]) as usize;
        let method = u16::from_le_bytes([raw[8], raw[9]]);
        let first_name = std::str::from_utf8(&raw[30..30 + name_len]).unwrap();
        assert!(first_name.starts_with("bin64/BSX/scripts/my_test_tweaks/"));
        assert_eq!(exp.layout, "bin64_root");
        assert!(exp.nexus_bbcode.contains("My Test Tweaks") && exp.nexus_markdown.contains("Approve & Enable"));
        assert!(exp.enroll_command.contains("cdal-studio enroll"));

        let bsx_zip = root.join("release_bsx.zip");
        let exp2 = export_mod_zip_with_layout(&cat, &mod_dir, &bsx_zip, ExportLayout::BsxScripts).unwrap();
        assert_eq!(exp2.layout, "bsx_scripts");
        let raw2 = fs::read(&bsx_zip).unwrap();
        let name_len2 = u16::from_le_bytes([raw2[26], raw2[27]]) as usize;
        assert!(std::str::from_utf8(&raw2[30..30 + name_len2]).unwrap().starts_with("BSX/scripts/my_test_tweaks/"));

        // Valid v3 tweaks.json produces zero warnings.
        fs::write(
            mod_dir.join("tweaks.json"),
            br#"{"schema_version":3,"items":{"1980":{"cooldown_ms":250}},"stores":{"1":{"sell_percents":150,"is_blocked":false}},"buffs":{"2":{"max_level":10,"use_global_timer":true}},"craft_tools":{"1":{"fail_item_row":1980}}}"#,
        )
        .unwrap();
        let ok_zip = root.join("ok_v3.zip");
        let exp_v3 = export_mod_zip(&cat, &mod_dir, &ok_zip).unwrap();
        assert!(!exp_v3.warnings.iter().any(|w| w.contains("tweaks.json")), "{:?}", exp_v3.warnings);

        // Valid v4 tweaks.json with recipes + Wave 20 gameplay/hooks produces zero warnings.
        fs::write(
            mod_dir.join("tweaks.json"),
            br#"{"schema_version":4,"recipes":{"1":{"craft_tool_row":2,"required_knowledge_row":0,"apply_enchant_level":false,"material_count_scale":0.5}},"gameplay":{"wind_scale":1.5,"parry_range_scale":1.25,"fish_catch_multiplier":3,"dragon_anywhere":true},"hooks":[{"channel":"on_wind","mult":1.5,"add":0.0,"priority":0,"enabled":true}]}"#,
        )
        .unwrap();
        let v4_zip = root.join("ok_v4.zip");
        let exp_v4 = export_mod_zip(&cat, &mod_dir, &v4_zip).unwrap();
        assert!(!exp_v4.warnings.iter().any(|w| w.contains("tweaks.json")), "{:?}", exp_v4.warnings);

        // Valid v5 tweaks.json with all 13 API 8 gameplay keys produces zero warnings.
        fs::write(
            mod_dir.join("tweaks.json"),
            br#"{"schema_version":5,"gameplay":{"attack_speed_scale":1.2,"action_speed_scale":1.15,"move_speed_stat_scale":1.1,"knockback_scale":1.5,"life_steal":0.15,"groggy_scale":1.4,"hp_regen_scale":2.0,"stamina_regen_scale":2.5,"mp_regen_scale":1.5,"day_speed":2.0,"fast_travel_anywhere":true,"no_fall_damage":true,"resolution_scale":0.75}}"#,
        )
        .unwrap();
        let v5_zip = root.join("ok_v5.zip");
        let exp_v5 = export_mod_zip(&cat, &mod_dir, &v5_zip).unwrap();
        assert!(!exp_v5.warnings.iter().any(|w| w.contains("tweaks.json")), "{:?}", exp_v5.warnings);

        // Valid v6 tweaks.json with camera/gamepad/hud/blood/physics sections and API 9 hooks produces zero warnings.
        fs::write(
            mod_dir.join("tweaks.json"),
            br#"{"schema_version":6,"camera":{"distance_scale":1.35,"offset_x":0.4,"turn_speed":1.2,"pitch_zoom":false},"gamepad":{"sensitivity":1.4,"inner_deadzone":0.08,"curve":1.2},"hud":{"letterbox":false,"hide_elements":["CompassPanel"]},"blood":{"decal_lifetime_scale":10.0,"splatter_scale":1.5,"pool_scale":1.4,"pool_lifetime_scale":6.0,"max_body_decals":24},"physics":{"destruction_persistent":true,"npc_collision":false,"ragdoll":{"instant_free_fall":true,"motor_stiffness":0.5,"corpse_lifetime_sec":180.0,"max_dead_bodies":100}},"hooks":[{"channel":"on_camera_distance","mult":1.15,"add":0.0,"priority":0,"enabled":true}]}"#,
        )
        .unwrap();
        let v6_zip = root.join("ok_v6.zip");
        let exp_v6 = export_mod_zip(&cat, &mod_dir, &v6_zip).unwrap();
        assert!(!exp_v6.warnings.iter().any(|w| w.contains("tweaks.json")), "{:?}", exp_v6.warnings);

        // Invalid v6 ranges and removed keys warn cleanly.
        let mut v6_bad_warn = Vec::new();
        fs::write(
            mod_dir.join("tweaks.json"),
            br#"{"schema_version":6,"camera":{"distance_scale":9.0,"auto_follow":false},"hud":{"minimap_icon_scale":1.2},"blood":{"decal_fade_scale":99.0,"max_body_decals":64},"physics":{"ragdoll":{"motor_stiffness":2.5}},"hooks":[{"channel":"on_minimap_icon_scale","mult":1.2}]}"#,
        )
        .unwrap();
        validate_tweaks_file(&mod_dir, &mut v6_bad_warn);
        assert!(v6_bad_warn.iter().any(|w| w.contains("distance_scale")));
        assert!(v6_bad_warn.iter().any(|w| w.contains("auto_follow")));
        assert!(v6_bad_warn.iter().any(|w| w.contains("minimap_icon_scale")));
        assert!(v6_bad_warn.iter().any(|w| w.contains("decal_fade_scale")));
        assert!(v6_bad_warn.iter().any(|w| w.contains("max_body_decals")));
        assert!(v6_bad_warn.iter().any(|w| w.contains("motor_stiffness")));
        assert!(v6_bad_warn.iter().any(|w| w.contains("on_minimap_icon_scale")));

        // Valid v7 tweaks.json with UTF-8 BOM, localized strings, and key:<u32> per-slot recipe counts produces zero warnings.
        let mut v7_ok_warn = Vec::new();
        fs::write(
            mod_dir.join("tweaks.json"),
            "\u{feff}{\"schema_version\":7,\"recipes\":{\"key:1234\":{\"fixed_material_counts\":{\"0\":2},\"group_material_counts\":{\"1\":1}}},\"strings\":{\"ENG\":{\"1\":{\"1001\":\"Hint text\"}},\"*\":{\"2\":{\"2002\":\"Universal\"}}}}",
        )
        .unwrap();
        validate_tweaks_file(&mod_dir, &mut v7_ok_warn);
        assert!(v7_ok_warn.is_empty(), "{:?}", v7_ok_warn);

        // Invalid v7 strings and recipe slot fields warn cleanly.
        let mut v7_bad_warn = Vec::new();
        fs::write(
            mod_dir.join("tweaks.json"),
            br#"{"schema_version":7,"recipes":{"key:bad":{"fixed_material_counts":{"0":1}},"1":{"group_material_counts":{"32":1}}},"strings":{"ZZZ":{"1":{"1":"x"}},"ENG":{"99":{"1":"x"},"1":{"0":"x"}}}}"#,
        )
        .unwrap();
        validate_tweaks_file(&mod_dir, &mut v7_bad_warn);
        assert!(v7_bad_warn.iter().any(|w| w.contains("key:bad")));
        assert!(v7_bad_warn.iter().any(|w| w.contains("group_material_counts")));
        assert!(v7_bad_warn.iter().any(|w| w.contains("ZZZ")));
        assert!(v7_bad_warn.iter().any(|w| w.contains("category")));
        assert!(v7_bad_warn.iter().any(|w| w.contains("positive uint64")));

        // Data-only strings-only tweaks.json v7 pack does not require Lua.ServerCommands in deploy_preflight.
        let str_pack = root.join("strings_pack");
        fs::create_dir_all(&str_pack).unwrap();
        fs::write(
            str_pack.join("script.json"),
            br#"{"name":"Strings Pack","version":"1.0","lua_api":9,"changes":true,"data_only":true}"#,
        )
        .unwrap();
        fs::write(
            str_pack.join("tweaks.json"),
            br#"{"schema_version":7,"strings":{"ENG":{"1":{"1001":"Hint"}}}}"#,
        )
        .unwrap();
        let str_pre = deploy_preflight(&str_pack, &root).unwrap();
        assert!(!str_pre.items.iter().any(|i| i.key == "Lua.ServerCommands"), "{:?}", str_pre.items);

        // Adding a recipes section flips deploy_preflight back to requiring Lua.ServerCommands.
        fs::write(
            str_pack.join("tweaks.json"),
            br#"{"schema_version":7,"recipes":{"key:1":{"group_material_counts":{"0":1}}}}"#,
        )
        .unwrap();
        let rec_pre = deploy_preflight(&str_pack, &root).unwrap();
        assert!(rec_pre.items.iter().any(|i| i.key == "Lua.ServerCommands"), "{:?}", rec_pre.items);

        // Invalid tweaks.json produces an export warning cleanly.
        fs::write(mod_dir.join("tweaks.json"), br#"{"items":{"99999":{"max_stack":0}}}"#).unwrap();
        let warn_zip = root.join("warn.zip");
        let exp_w = export_mod_zip(&cat, &mod_dir, &warn_zip).unwrap();
        assert!(exp_w.warnings.iter().any(|w| w.contains("tweaks.json")));
        let _ = fs::remove_file(mod_dir.join("tweaks.json"));
        let payload = &raw[30 + name_len + extra_len..30 + name_len + extra_len + comp_size];
        let mut inflated = Vec::new();
        if method == 8 {
            flate2::read::DeflateDecoder::new(payload).read_to_end(&mut inflated).unwrap();
        } else {
            inflated.extend_from_slice(payload);
        }
        assert!(!inflated.is_empty());
        assert!(!String::from_utf8_lossy(&raw).contains("secret.json"));
        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn deploy_preflight_detects_and_clears_missing_ini_flags() {
        let root = temp_dir("preflight");
        let src = root.join("my_cam");
        let bin64 = root.join("bin64");
        fs::create_dir_all(&src).unwrap();
        fs::create_dir_all(bin64.join("BSX/plugins")).unwrap();
        fs::write(
            src.join("script.json"),
            br#"{"name":"My Cam","version":"1.0","lua_api":4,"changes":true,"uses":["ui","snapshots","server_commands"]}"#,
        )
        .unwrap();
        fs::write(
            src.join("main.lua"),
            b"local p = bsx.ui.panel('Cam')\nbsx.save.get('k')\nbsx.hotkey('f8', function() end)\ngame.camera.set_free_cam(true)\n",
        )
        .unwrap();

        let pre = deploy_preflight(&src, &bin64).unwrap();
        assert_eq!(pre.missing_count, 3); // ServerCommands, Overlay.Enabled, BSX.CoSave (SnapshotProvider and Keys default to 1)
        assert!(pre.items.iter().any(|i| i.key == "BSX.Keys" && i.ok));
        assert!(pre.items.iter().any(|i| i.key == "Lua.SnapshotProvider" && i.ok));

        let updates: Vec<(String, String)> = pre
            .items
            .iter()
            .filter(|i| !i.ok)
            .map(|i| (i.key.clone(), i.wanted.clone()))
            .collect();
        bsx_config::set(&bin64, &updates).unwrap();

        let post = deploy_preflight(&src, &bin64).unwrap();
        assert_eq!(post.missing_count, 0);
        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn parses_mock_world_runner_stdout() {
        let sample = "\
mock-world run of x, 1 s [fast]\n\
info  [BSX.Lua] [photo_studio] PHOTO_STUDIO_READY\n\
\n\
scripts at the end:\n\
  photo_studio (Photo Studio): on; peak memory 154540 bytes, last callback 0.00 ms\n\
\n\
ui panels: 2\n\
  [photo_studio] Photo Studio (29/32 widgets)\n\
  [photo_studio] Photo Studio: DOF & Lighting (22/32 widgets)\n\
Mock-world run only: simulated snapshot/server state. Verify in game too.\n";
        let (scripts, panels, lines) = parse_offline_output(sample, "");
        assert_eq!(scripts.len(), 1);
        assert_eq!(scripts[0].folder, "photo_studio");
        assert_eq!(scripts[0].state, "on");
        assert_eq!(panels.len(), 2);
        assert_eq!(panels[0].widgets, 29);
        assert_eq!(panels[1].widgets, 22);
        assert!(!lines.is_empty());
    }

    #[test]
    fn script_manager_enable_disable_approval_and_zip_import() {
        let root = temp_dir("mgr");
        let bin64 = root.join("bin64");
        let mod_src = root.join("cool_hud");
        fs::create_dir_all(&mod_src).unwrap();
        fs::write(
            mod_src.join("script.json"),
            br#"{"name":"Cool HUD","version":"1.2","lua_api":4,"changes":true,"uses":["ui"]}"#,
        )
        .unwrap();
        fs::write(mod_src.join("main.lua"), b"bsx.log('cool')\n").unwrap();

        let zip_path = root.join("cool_hud.zip");
        let cat = Catalog::embedded().unwrap();
        export_mod_zip(&cat, &mod_src, &zip_path).unwrap();

        // Import into bin64/BSX/scripts without pre-approving changes
        let imp = import_mod_zip(&zip_path, &bin64).unwrap();
        assert_eq!(imp.script_id, "cool_hud");
        assert!(imp.changes);
        assert!(imp.needs_approval);
        assert!(bin64.join("BSX/scripts/cool_hud/main.lua").is_file());

        let listed = list_installed_scripts(&bin64).unwrap();
        assert_eq!(listed.len(), 1);
        assert!(listed[0].enabled);
        assert!(listed[0].needs_approval);

        // Approve, then revoke
        let app = set_script_approval(&bin64, "cool_hud", true).unwrap();
        assert!(app.approved_changes && !app.needs_approval);
        let rev = set_script_approval(&bin64, "cool_hud", false).unwrap();
        assert!(!rev.approved_changes && rev.needs_approval);

        // Disable (moves to BSX/scripts_disabled) and re-enable
        let dis = set_script_enabled(&bin64, "cool_hud", false).unwrap();
        assert!(!dis.enabled);
        assert!(bin64.join("BSX/scripts_disabled/cool_hud/main.lua").is_file());
        assert!(!bin64.join("BSX/scripts/cool_hud").exists());
        let en = set_script_enabled(&bin64, "cool_hud", true).unwrap();
        assert!(en.enabled);
        assert!(bin64.join("BSX/scripts/cool_hud/main.lua").is_file());

        // .luarc.json writer
        let (luarc, _) = write_luarc_for_project(&mod_src, None).unwrap();
        let luarc_txt = fs::read_to_string(luarc).unwrap();
        assert!(luarc_txt.contains("LuaJIT") && luarc_txt.contains("bsx"));

        // Consent approval unlocks both SHA-256 and missing INI capabilities in one call (including explicit SnapshotProvider=0)
        bsx_config::set(&bin64, &[("Lua.SnapshotProvider".into(), "0".into())]).unwrap();
        let cap_src = root.join("cap_mod");
        fs::create_dir_all(&cap_src).unwrap();
        fs::write(
            cap_src.join("script.json"),
            br#"{"name":"Cap Mod","version":"1.0","lua_api":4,"changes":true,"uses":["server_commands","snapshots"]}"#,
        )
        .unwrap();
        fs::write(cap_src.join("main.lua"), b"game.gameplay.set_move_speed(1.5)\n").unwrap();
        let cap_zip = root.join("cap_mod.zip");
        export_mod_zip(&cat, &cap_src, &cap_zip).unwrap();
        let cap_imp = import_mod_zip(&cap_zip, &bin64).unwrap();
        assert!(cap_imp.needs_approval);
        let consent = approve_with_capabilities(&bin64, "cap_mod").unwrap();
        assert!(consent.script.approved_changes && consent.script.missing_caps.is_empty());
        assert!(!consent.script.needs_approval);
        assert!(consent.enabled_caps.iter().any(|c| c == "Lua.ServerCommands"));
        assert!(consent.enabled_caps.iter().any(|c| c == "Lua.SnapshotProvider"));
        assert!(consent.restart_required);

        // Redeploy removes stale deleted files and normalizes game root path
        fs::write(bin64.join("CrimsonDesert.exe"), b"").unwrap();
        fs::write(cap_src.join("old_helper.lua"), b"return {}\n").unwrap();
        deploy_and_approve(&cap_src, &root, None).unwrap();
        assert!(bin64.join("BSX/scripts/cap_mod/old_helper.lua").is_file());
        fs::remove_file(cap_src.join("old_helper.lua")).unwrap();
        deploy_and_approve(&cap_src, &root, None).unwrap();
        assert!(!bin64.join("BSX/scripts/cap_mod/old_helper.lua").exists());

        // Strict tweaks validation checks bounds and item/hook fields
        let mut tw_warnings = Vec::new();
        fs::write(
            cap_src.join("tweaks.json"),
            br#"{"schema_version":5,"items":{"10":{"cooldown_ms":100,"bogus":1}},"gameplay":{"day_speed":25,"parry_window_scale":0.2},"hooks":[{"channel":"on_damage","target":"bogus"}]}"#,
        )
        .unwrap();
        validate_tweaks_file(&cap_src, &mut tw_warnings);
        let joined = tw_warnings.join("\n");
        assert!(joined.contains("bogus"));
        assert!(joined.contains("day_speed"));
        assert!(joined.contains("parry_window_scale"));
        assert!(joined.contains("invalid field \"target\""));

        // Export ZIP checks UI overlay note and positional enroll command
        fs::write(cap_src.join("main.lua"), b"bsx.draw.rect(1,2,3,4)\n").unwrap();
        let exp2 = root.join("cap_mod.zip");
        let out2 = export_mod_zip(&cat, &cap_src, &exp2).unwrap();
        assert!(out2.nexus_markdown.contains("Enabled=1"));
        assert!(out2.nexus_markdown.contains("Crimson Desert\\bin64"));
        assert!(out2.enroll_command.starts_with("cdal-studio enroll \""));

        // Preflight detects bsx.draw & gamepad events
        fs::write(cap_src.join("main.lua"), b"bsx.draw.rect(1,2,3,4)\nbsx.on('gamepad', function() end)\n").unwrap();
        let pre2 = deploy_preflight(&cap_src, &root).unwrap();
        assert!(pre2.items.iter().any(|i| i.key == "Overlay.Enabled"));
        assert!(pre2.items.iter().any(|i| i.key == "BSX.Gamepad"));

        let kit_rel = install_helper_kit(&cap_src).unwrap();
        assert_eq!(kit_rel, "lib/kit.lua");
        assert!(cap_src.join("lib/kit.lua").is_file());
        let prompt = render_lua_agent_prompt(&cap_src, "Add an F10 God Mode toggle", None, Some(&bin64));
        assert!(prompt.contains("Add an F10 God Mode toggle"));
        assert!(prompt.contains("require('lib.kit')"));
        assert!(prompt.contains("list_bsx_lua_api"));

        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn crimson_frame_gallery_clone_deploy_export_keeps_catalogs_and_locales() {
        let examples = list_gallery_examples(None);
        let psp = examples
            .iter()
            .find(|e| e.id == "crimson_frame")
            .expect("crimson_frame in gallery");
        assert!(psp.summary.contains("4,806 catalog entries"));

        let root = temp_dir("psp-bundled-data");
        let work = root.join("work");
        fs::create_dir_all(&work).unwrap();
        let created = clone_gallery_example(None, "crimson_frame", &work, "My Pose Studio", "AuthorY").unwrap();
        let mod_dir = PathBuf::from(&created.folder);
        assert!(mod_dir.join("locales/ENG.json").is_file());
        assert!(mod_dir.join("data/catalogs/manifest.tsv").is_file());

        let h_before = changes_sha256(&mod_dir).unwrap();
        fs::write(mod_dir.join("data/secret.json"), b"{\"token\":1}").unwrap();
        let h_after = changes_sha256(&mod_dir).unwrap();
        assert_eq!(h_before, h_after);

        let bin64 = root.join("game/bin64");
        fs::create_dir_all(&bin64).unwrap();
        fs::write(bin64.join("CrimsonDesert.exe"), b"").unwrap();
        let target_data = bin64.join("BSX/scripts/my_pose_studio/data");
        fs::create_dir_all(&target_data).unwrap();
        fs::write(target_data.join("bookmarks.json"), b"{\"keep\":true}").unwrap();

        deploy_and_approve(&mod_dir, &bin64, None).unwrap();
        assert!(bin64.join("BSX/scripts/my_pose_studio/locales/ENG.json").is_file());
        assert!(bin64.join("BSX/scripts/my_pose_studio/data/catalogs/manifest.tsv").is_file());
        assert!(target_data.join("bookmarks.json").is_file());

        let cat = Catalog::embedded().unwrap();
        let zip_path = root.join("psp_export.zip");
        export_mod_zip(&cat, &mod_dir, &zip_path).unwrap();
        let raw = fs::read(&zip_path).unwrap();
        let has_entry = |needle: &str| raw.windows(needle.len()).any(|w| w == needle.as_bytes());
        assert!(has_entry("data/catalogs/manifest.tsv"));
        assert!(has_entry("locales/ENG.json"));
        assert!(!has_entry("data/secret.json"));

        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn drop_inspect_and_install_preserves_user_data_and_blocks_non_lua() {
        let root = temp_dir("drop-install");
        let bin64 = root.join("game/bin64");
        fs::create_dir_all(&bin64).unwrap();
        fs::write(bin64.join("CrimsonDesert.exe"), b"").unwrap();

        // 1. Unsupported extensions rejected with clear messages
        let pak = root.join("outfit.pak");
        let asi = root.join("cool.asi");
        let rar = root.join("pack.rar");
        fs::write(&pak, b"pak").unwrap();
        fs::write(&asi, b"asi").unwrap();
        fs::write(&rar, b"rar").unwrap();
        assert!(inspect_bsx_lua_source(&pak, &bin64).unwrap_err().to_string().contains(".pak"));
        assert!(inspect_bsx_lua_source(&asi, &bin64).unwrap_err().to_string().contains(".asi"));
        assert!(inspect_bsx_lua_source(&rar, &bin64).unwrap_err().to_string().contains(".rar"));

        // 2. Hybrid ZIP containing a .dll / .asi outside the script folder is rejected
        let hybrid_zip = root.join("hybrid.zip");
        write_zip_bundle(
            &hybrid_zip,
            &[
                ("MyMod.asi".into(), b"MZ".to_vec()),
                (
                    "BSX/scripts/helper/script.json".into(),
                    br#"{"name":"Helper","version":"1.0.0","lua_api":9}"#.to_vec(),
                ),
                ("BSX/scripts/helper/main.lua".into(), b"bsx.log('hi')\n".to_vec()),
            ],
        )
        .unwrap();
        assert!(inspect_bsx_lua_source(&hybrid_zip, &bin64).unwrap_err().to_string().contains("MyMod.asi"));

        // 3. Multi-script nested ZIP inspects and installs cleanly
        let pack_zip = root.join("multi_pack.zip");
        write_zip_bundle(
            &pack_zip,
            &[
                (
                    "ReleaseWrapper/BSX/scripts/mod_alpha/script.json".into(),
                    br#"{"name":"Mod Alpha","version":"1.0.0","author":"Alice","lua_api":9,"changes":true}"#.to_vec(),
                ),
                ("ReleaseWrapper/BSX/scripts/mod_alpha/main.lua".into(), b"bsx.log('a1')\n".to_vec()),
                ("ReleaseWrapper/BSX/scripts/mod_alpha/stale.lua".into(), b"return 1\n".to_vec()),
                (
                    "ReleaseWrapper/BSX/scripts/mod_alpha/data/catalogs/items.tsv".into(),
                    b"id\tname\n1\told\n".to_vec(),
                ),
                (
                    "ReleaseWrapper/BSX/scripts/mod_beta/script.json".into(),
                    br#"{"name":"Mod Beta","version":"2.0.0","lua_api":9}"#.to_vec(),
                ),
                ("ReleaseWrapper/BSX/scripts/mod_beta/main.lua".into(), b"bsx.log('b1')\n".to_vec()),
            ],
        )
        .unwrap();

        let prev = inspect_bsx_lua_source(&pack_zip, &bin64).unwrap();
        assert_eq!(prev.source_kind, "zip");
        assert_eq!(prev.scripts.len(), 2);
        assert_eq!(prev.scripts[0].script_id, "mod_alpha");
        assert!(!prev.scripts[0].already_installed);
        assert!(prev.scripts[0].changes);
        assert_eq!(prev.scripts[0].author.as_deref(), Some("Alice"));
        assert_eq!(prev.scripts[1].script_id, "mod_beta");
        assert!(!prev.scripts[1].changes);

        let out = install_bsx_lua_source(&pack_zip, &bin64).unwrap();
        assert_eq!(out.installed.len(), 2);
        assert!(out.installed[0].needs_approval);
        assert!(!out.installed[1].needs_approval);
        assert!(bin64.join("BSX/scripts/mod_alpha/stale.lua").is_file());

        // Approve mod_alpha, then reinstall the exact same unchanged ZIP: needs_approval stays false
        set_script_approval(&bin64, "mod_alpha", true).unwrap();
        let same_reinstall = install_bsx_lua_source(&pack_zip, &bin64).unwrap();
        assert!(same_reinstall.installed[0].updated);
        assert!(!same_reinstall.installed[0].needs_approval);

        // Add user settings.ini and user data/bookmarks.json, then update from an extracted folder
        let installed_alpha = bin64.join("BSX/scripts/mod_alpha");
        fs::write(installed_alpha.join("settings.ini"), b"volume=50\n").unwrap();
        fs::write(installed_alpha.join("data/bookmarks.json"), b"[\"home\"]").unwrap();

        // Dropping the already-installed target folder flags same_location
        let self_prev = inspect_bsx_lua_source(&installed_alpha, &bin64).unwrap();
        assert_eq!(self_prev.scripts.len(), 1);
        assert!(self_prev.scripts[0].same_location);
        assert!(install_bsx_lua_source(&installed_alpha, &bin64).is_err());

        // Prepare an updated folder (v1.1.0), dropping its script.json directly
        let update_dir = root.join("extracted/mod_alpha");
        fs::create_dir_all(update_dir.join("data/catalogs")).unwrap();
        fs::write(
            update_dir.join("script.json"),
            br#"{"name":"Mod Alpha","version":"1.1.0","lua_api":9,"changes":true}"#,
        )
        .unwrap();
        fs::write(update_dir.join("main.lua"), b"bsx.log('a2')\n").unwrap();
        fs::write(update_dir.join("data/catalogs/items.tsv"), b"id\tname\n1\tnew\n").unwrap();

        let upd_prev = inspect_bsx_lua_source(&update_dir.join("script.json"), &bin64).unwrap();
        assert_eq!(upd_prev.source_kind, "folder");
        assert_eq!(upd_prev.scripts.len(), 1);
        assert!(upd_prev.scripts[0].already_installed);
        assert_eq!(upd_prev.scripts[0].existing_version.as_deref(), Some("1.0.0"));
        assert!(upd_prev.scripts[0].has_user_data);

        let upd_out = install_bsx_lua_source(&update_dir.join("script.json"), &bin64).unwrap();
        assert_eq!(upd_out.installed.len(), 1);
        assert!(upd_out.installed[0].updated);
        assert!(upd_out.installed[0].preserved_user_data);
        assert!(upd_out.installed[0].needs_approval);
        assert_eq!(fs::read_to_string(installed_alpha.join("settings.ini")).unwrap(), "volume=50\n");
        assert_eq!(fs::read_to_string(installed_alpha.join("data/bookmarks.json")).unwrap(), "[\"home\"]");
        assert_eq!(
            fs::read_to_string(installed_alpha.join("data/catalogs/items.tsv")).unwrap(),
            "id\tname\n1\tnew\n"
        );
        assert!(!installed_alpha.join("stale.lua").exists());

        // Removing a script deletes its folder and clears BSX.Lua.dll.ini approval keys
        set_script_approval(&bin64, "mod_alpha", true).unwrap();
        let rem = remove_installed_script(&bin64, "mod_alpha").unwrap();
        assert_eq!(rem.script_id, "mod_alpha");
        assert_eq!(rem.name, "Mod Alpha");
        assert!(rem.removed_active);
        assert!(!installed_alpha.exists());
        let ini_after = fs::read_to_string(bin64.join("BSX/plugins/BSX.Lua.dll.ini")).unwrap();
        assert!(!ini_after.contains("mod_alpha="));

        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn ui_skin_disk_load_save_delete_list_and_traversal_rejection() {
        // Strict owner validation
        assert!(valid_ui_skin_owner("crimson_frame"));
        assert!(valid_ui_skin_owner("my-mod.v2"));
        assert!(valid_ui_skin_owner("__studio_preview__"));
        assert!(valid_ui_skin_owner("a"));
        assert!(valid_ui_skin_owner(&"a".repeat(63)));
        assert!(!valid_ui_skin_owner(""));
        assert!(!valid_ui_skin_owner(&"a".repeat(64)));
        assert!(!valid_ui_skin_owner("."));
        assert!(!valid_ui_skin_owner(".."));
        assert!(!valid_ui_skin_owner("a..b"));
        assert!(!valid_ui_skin_owner(".hidden"));
        assert!(!valid_ui_skin_owner("trailing."));
        assert!(!valid_ui_skin_owner("../escape"));
        assert!(!valid_ui_skin_owner("sub/mod"));
        assert!(!valid_ui_skin_owner("sub\\mod"));
        assert!(!valid_ui_skin_owner("C:mod"));
        assert!(!valid_ui_skin_owner("bad space"));

        let root = temp_dir("ui-skins");
        let bin64 = root.join("bin64");
        fs::create_dir_all(bin64.join("BSX/scripts/crimson_frame")).unwrap();
        fs::write(bin64.join("CrimsonDesert.exe"), b"").unwrap();
        fs::write(bin64.join("BSX/scripts/crimson_frame/main.lua"), b"-- untouched\n").unwrap();
        fs::write(
            bin64.join("BSX/scripts/crimson_frame/script.json"),
            br#"{"name":"Crimson Frame","version":"1.0"}"#,
        )
        .unwrap();

        // Empty list and missing skin initially (works via game root OR bin64)
        assert!(list_ui_skins(&root).unwrap().is_empty());
        assert_eq!(load_ui_skin(&root, "crimson_frame").unwrap(), None);
        assert!(!delete_ui_skin(&root, "crimson_frame").unwrap());

        // Traversal and bad JSON/size rejections
        assert!(save_ui_skin(&bin64, "../evil", r#"{"schema":"bsx.skin/1"}"#).is_err());
        assert!(save_ui_skin(&bin64, "a/b", r#"{"schema":"bsx.skin/1"}"#).is_err());
        assert!(load_ui_skin(&bin64, "..\\evil").is_err());
        assert!(delete_ui_skin(&bin64, "C:evil").is_err());
        assert!(save_ui_skin(&bin64, "crimson_frame", "not-json").is_err());
        assert!(save_ui_skin(&bin64, "crimson_frame", "[]").is_err());
        assert!(save_ui_skin(&bin64, "crimson_frame", r#"{"schema":"wrong/9"}"#).is_err());
        let oversized = format!(r#"{{"schema":"bsx.skin/1","pad":"{}"}}"#, "x".repeat(MAX_UI_SKIN_JSON_BYTES));
        assert!(save_ui_skin(&bin64, "crimson_frame", &oversized).is_err());

        // Save, load, overwrite, list, and delete strictly in bin64/BSX/ui_skins/<owner>.json
        let skin_v1 = r#"{"schema":"bsx.skin/1","owner":"crimson_frame","enabled":true,"style":{"radius":2}}"#;
        let saved = save_ui_skin(&root, "crimson_frame", skin_v1).unwrap();
        assert_eq!(saved, bin64.join("BSX").join("ui_skins").join("crimson_frame.json"));
        assert_eq!(load_ui_skin(&bin64, "crimson_frame").unwrap().as_deref(), Some(skin_v1));

        let skin_v2 = r#"{"schema":"bsx.skin/1","owner":"crimson_frame","enabled":true,"style":{"radius":3}}"#;
        save_ui_skin(&bin64, "crimson_frame", skin_v2).unwrap();
        assert_eq!(load_ui_skin(&root, "crimson_frame").unwrap().as_deref(), Some(skin_v2));

        save_ui_skin(&bin64, "arc_beacon", r#"{"schema":"bsx.skin/1","owner":"arc_beacon","enabled":true}"#).unwrap();
        // Stray non-owner or non-json files in ui_skins are ignored by list_ui_skins
        fs::write(bin64.join("BSX/ui_skins/readme.txt"), b"ignore").unwrap();
        assert_eq!(
            list_ui_skins(&root).unwrap(),
            vec!["arc_beacon".to_string(), "crimson_frame".to_string()]
        );

        // Script folder files were never modified
        assert_eq!(
            fs::read_to_string(bin64.join("BSX/scripts/crimson_frame/main.lua")).unwrap(),
            "-- untouched\n"
        );
        assert_eq!(
            fs::read_to_string(bin64.join("BSX/scripts/crimson_frame/script.json")).unwrap(),
            r#"{"name":"Crimson Frame","version":"1.0"}"#
        );

        assert!(delete_ui_skin(&bin64, "crimson_frame").unwrap());
        assert!(!delete_ui_skin(&bin64, "crimson_frame").unwrap());
        assert_eq!(load_ui_skin(&bin64, "crimson_frame").unwrap(), None);
        assert_eq!(list_ui_skins(&bin64).unwrap(), vec!["arc_beacon".to_string()]);

        let _ = fs::remove_dir_all(&root);
    }

    #[test]
    fn parses_ui_dump_json_stdout_and_maps_languages() {
        let stdout = "\
mock-world run of crimson_frame, 0 s [fast]\n\
info  [BSX.Lua] [crimson_frame] ready\n\
BSX_UI_DUMP_JSON:{\"ok\":true,\"source\":\"offline\",\"panels\":[{\"panel_id\":1,\"owner\":\"crimson_frame\",\"title\":\"Crimson Frame\",\"widgets\":[{\"widget_id\":1,\"kind\":2,\"kind_name\":\"button\",\"key\":\"button:Reset All\",\"label\":\"Reset All\"}]}]}\n\
Mock-world run only: simulated snapshot/server state.\n";
        let parsed = parse_ui_dump_stdout(stdout).unwrap();
        assert_eq!(parsed["ok"], true);
        assert_eq!(parsed["source"], "offline");
        assert_eq!(parsed["panels"][0]["owner"], "crimson_frame");
        assert_eq!(parsed["panels"][0]["widgets"][0]["key"], "button:Reset All");

        let err_stdout = "BSX_UI_DUMP_JSON:{\"ok\":false,\"error\":\"no ui service\"}\n";
        assert!(parse_ui_dump_stdout(err_stdout).unwrap_err().contains("no ui service"));
        assert!(parse_ui_dump_stdout("no dump line here\n").is_err());
        assert!(parse_ui_dump_stdout("BSX_UI_DUMP_JSON:{broken\n").is_err());

        assert_eq!(map_language_for_lua_runner("en"), Some("ENG"));
        assert_eq!(map_language_for_lua_runner("de"), Some("GER"));
        assert_eq!(map_language_for_lua_runner("es"), Some("SPA-ES"));
        assert_eq!(map_language_for_lua_runner("fr"), Some("FRE"));
        assert_eq!(map_language_for_lua_runner("ja"), Some("JPN"));
        assert_eq!(map_language_for_lua_runner("ko"), Some("KOR"));
        assert_eq!(map_language_for_lua_runner("zh-CN"), Some("ZHO-CN"));
        assert_eq!(map_language_for_lua_runner("zh_TW"), Some("ZHO-TW"));
        assert_eq!(map_language_for_lua_runner("KOR"), Some("KOR"));
        assert_eq!(map_language_for_lua_runner("pseudo"), None);
    }

    #[test]
    fn encodes_base64_rfc4648_vectors() {
        assert_eq!(encode_base64(b""), "");
        assert_eq!(encode_base64(b"f"), "Zg==");
        assert_eq!(encode_base64(b"fo"), "Zm8=");
        assert_eq!(encode_base64(b"foo"), "Zm9v");
        assert_eq!(encode_base64(b"foob"), "Zm9vYg==");
        assert_eq!(encode_base64(b"fooba"), "Zm9vYmE=");
        assert_eq!(encode_base64(b"foobar"), "Zm9vYmFy");
        assert_eq!(
            encode_base64(&[0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A]),
            "iVBORw0KGgo="
        );
    }

    #[test]
    fn ui_assets_skin_and_mod_scopes_security_dedup_and_magic_validation() {
        let root = temp_dir("ui-assets");
        let bin64 = root.join("game").join("bin64");
        let mod_dir = root.join("my_mod");
        let src_dir = root.join("imports");
        fs::create_dir_all(bin64.join("BSX/scripts/crimson_frame")).unwrap();
        fs::write(bin64.join("CrimsonDesert.exe"), b"").unwrap();
        fs::write(bin64.join("BSX/scripts/crimson_frame/main.lua"), b"-- untouched\n").unwrap();
        fs::create_dir_all(&mod_dir).unwrap();
        fs::create_dir_all(&src_dir).unwrap();

        let png_bytes: Vec<u8> = vec![0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0, 0, 0, 0];
        let jpg_bytes: Vec<u8> = vec![0xFF, 0xD8, 0xFF, 0xE0, 0, 16, b'J', b'F', b'I', b'F'];
        let mut bmp_bytes: Vec<u8> = vec![0u8; 18];
        bmp_bytes[0] = b'B';
        bmp_bytes[1] = b'M';
        let webp_bytes: Vec<u8> = b"RIFF\x24\x00\x00\x00WEBPVP8 ".to_vec();

        let src_png = src_dir.join("My Hero (Banner)!.PNG");
        let src_jpg = src_dir.join("card.jpg");
        let src_jpeg = src_dir.join("portrait.jpeg");
        let src_bmp = src_dir.join("frame.bmp");
        let src_webp = src_dir.join("CON.webp");
        let src_fake_png = src_dir.join("fake.png");
        let src_mismatch = src_dir.join("wrong.png");
        let src_exe = src_dir.join("evil.exe");
        let src_empty = src_dir.join("empty.png");

        fs::write(&src_png, &png_bytes).unwrap();
        fs::write(&src_jpg, &jpg_bytes).unwrap();
        fs::write(&src_jpeg, &jpg_bytes).unwrap();
        fs::write(&src_bmp, &bmp_bytes).unwrap();
        fs::write(&src_webp, &webp_bytes).unwrap();
        fs::write(&src_fake_png, b"not actually a png image").unwrap();
        fs::write(&src_mismatch, &jpg_bytes).unwrap();
        fs::write(&src_exe, b"MZ\x90\x00\x03\x00\x00\x00").unwrap();
        fs::write(&src_empty, b"").unwrap();

        // Reject invalid magic, mismatched magic/ext, blocked ext, empty, bad scope/owner
        assert!(import_ui_asset("skin", Some(&bin64), Some("crimson_frame"), None, &src_fake_png).is_err());
        assert!(import_ui_asset("skin", Some(&bin64), Some("crimson_frame"), None, &src_mismatch).is_err());
        assert!(import_ui_asset("skin", Some(&bin64), Some("crimson_frame"), None, &src_exe).is_err());
        assert!(import_ui_asset("skin", Some(&bin64), Some("crimson_frame"), None, &src_empty).is_err());
        assert!(import_ui_asset("skin", Some(&bin64), Some("../evil"), None, &src_png).is_err());
        assert!(import_ui_asset("skin", Some(&bin64), Some("a/b"), None, &src_png).is_err());
        assert!(import_ui_asset("invalid", Some(&bin64), Some("crimson_frame"), None, &src_png).is_err());

        // Reject > 8 MiB file without copying
        let oversized = src_dir.join("huge.png");
        let mut big = Vec::with_capacity(MAX_UI_ASSET_BYTES + 16);
        big.extend_from_slice(&png_bytes);
        big.resize(MAX_UI_ASSET_BYTES + 1, 0u8);
        fs::write(&oversized, &big).unwrap();
        assert!(import_ui_asset("skin", Some(&bin64), Some("crimson_frame"), None, &oversized).is_err());
        let _ = fs::remove_file(&oversized);

        // Skin scope: sanitize filename, deduplicate, support all 5 formats, never touch BSX/scripts
        let game_root = root.join("game");
        assert!(list_ui_assets("skin", Some(&game_root), Some("crimson_frame"), None).unwrap().is_empty());

        let e1 = import_ui_asset("skin", Some(&game_root), Some("crimson_frame"), None, &src_png).unwrap();
        assert_eq!(e1.name, "My_Hero__Banner.png");
        assert_eq!(e1.rel_path, "My_Hero__Banner.png");
        assert_eq!(e1.mime, "image/png");
        assert_eq!(e1.size_bytes, png_bytes.len() as u64);
        assert!(e1.data_url.starts_with("data:image/png;base64,iVBORw0KGgo"));
        assert!(bin64.join("BSX/ui_skins/assets/crimson_frame/My_Hero__Banner.png").is_file());

        let e2 = import_ui_asset("skin", Some(&bin64), Some("crimson_frame"), None, &src_png).unwrap();
        assert_eq!(e2.name, "My_Hero__Banner_2.png");

        let e_jpg = import_ui_asset("skin", Some(&bin64), Some("crimson_frame"), None, &src_jpg).unwrap();
        assert_eq!(e_jpg.mime, "image/jpeg");
        let e_jpeg = import_ui_asset("skin", Some(&bin64), Some("crimson_frame"), None, &src_jpeg).unwrap();
        assert_eq!(e_jpeg.mime, "image/jpeg");
        let e_bmp = import_ui_asset("skin", Some(&bin64), Some("crimson_frame"), None, &src_bmp).unwrap();
        assert_eq!(e_bmp.mime, "image/bmp");
        let e_webp = import_ui_asset("skin", Some(&bin64), Some("crimson_frame"), None, &src_webp).unwrap();
        assert_eq!(e_webp.name, "img_CON.webp");
        assert_eq!(e_webp.mime, "image/webp");

        // Stray bogus file in assets dir is skipped by list_ui_assets
        fs::write(bin64.join("BSX/ui_skins/assets/crimson_frame/corrupt.png"), b"junk").unwrap();
        fs::write(bin64.join("BSX/ui_skins/assets/crimson_frame/notes.txt"), b"ignore").unwrap();

        let listed = list_ui_assets("skin", Some(&game_root), Some("crimson_frame"), None).unwrap();
        assert_eq!(listed.len(), 6);

        // Read data URL via short name or prefixed skin asset path; reject traversal
        let d_short = read_ui_asset_data_url("skin", Some(&bin64), Some("crimson_frame"), None, &e1.rel_path).unwrap();
        assert_eq!(d_short, e1.data_url);
        let d_pref = read_ui_asset_data_url(
            "skin",
            Some(&bin64),
            Some("crimson_frame"),
            None,
            &format!("assets/crimson_frame/{}", e1.name),
        )
        .unwrap();
        assert_eq!(d_pref, e1.data_url);
        assert!(read_ui_asset_data_url("skin", Some(&bin64), Some("crimson_frame"), None, "../evil.png").is_err());
        assert!(read_ui_asset_data_url("skin", Some(&bin64), Some("crimson_frame"), None, "C:\\x.png").is_err());
        assert!(read_ui_asset_data_url("skin", Some(&bin64), Some("crimson_frame"), None, "sub/a.png").is_err());
        assert!(read_ui_asset_data_url("skin", Some(&bin64), Some("crimson_frame"), None, "corrupt.png").is_err());

        // Delete works and rejects traversal
        assert!(delete_ui_asset("skin", Some(&bin64), Some("crimson_frame"), None, &e2.rel_path).unwrap());
        assert!(!delete_ui_asset("skin", Some(&bin64), Some("crimson_frame"), None, &e2.rel_path).unwrap());
        assert!(delete_ui_asset("skin", Some(&bin64), Some("crimson_frame"), None, "..\\other.png").is_err());

        // Script folder untouched
        assert_eq!(
            fs::read_to_string(bin64.join("BSX/scripts/crimson_frame/main.lua")).unwrap(),
            "-- untouched\n"
        );

        // Mod scope: writes to <mod_dir>/assets/ and returns assets/<name>
        let m1 = import_ui_asset("mod", None, None, Some(&mod_dir), &src_bmp).unwrap();
        assert_eq!(m1.name, "frame.bmp");
        assert_eq!(m1.rel_path, "assets/frame.bmp");
        assert!(mod_dir.join("assets/frame.bmp").is_file());
        assert_eq!(
            read_ui_asset_data_url("mod", None, None, Some(&mod_dir), "assets/frame.bmp").unwrap(),
            m1.data_url
        );
        assert_eq!(
            read_ui_asset_data_url("mod", None, None, Some(&mod_dir), "frame.bmp").unwrap(),
            m1.data_url
        );
        assert!(delete_ui_asset("mod", None, None, Some(&mod_dir), "assets/frame.bmp").unwrap());
        assert!(!delete_ui_asset("mod", None, None, Some(&mod_dir), "assets/frame.bmp").unwrap());

        // Verify <= 64 listing cap
        let cap_mod = root.join("cap_mod");
        fs::create_dir_all(cap_mod.join("assets")).unwrap();
        for i in 0..68u32 {
            fs::write(cap_mod.join("assets").join(format!("tex_{i:02}.png")), &png_bytes).unwrap();
        }
        let capped = list_ui_assets("mod", None, None, Some(&cap_mod)).unwrap();
        assert_eq!(capped.len(), MAX_UI_ASSETS_LIST);

        let _ = fs::remove_dir_all(&root);
    }

    #[cfg(windows)]
    #[test]
    #[ignore = "requires a matching bsx_overlay_snap build and D3D11"]
    fn native_designer_round_trip() {
        let request = OverlaySnapshotRequest {
            owner: "camera_studio".into(),
            mode: "custom".into(),
            panels_json: String::new(),
            skin_json: None,
            custom_ui_json: Some(r#"{"schema":"bsx.ui/1","id":"preview",
                "surfaces":[{"id":"main","kind":"window","w":360,"h":300,"children":[
                    {"id":"fov","kind":"ring","bind":"lens","dial":true,"min":0,"max":100,
                     "start_angle":135,"end_angle":405,"step":1}]}]}"#.into()),
            active_panel_id: None,
            game_dir: None,
            mod_dir: None,
            sdk_dir: None,
            theme: Some("crimson_dark".into()),
            ui_scale: Some(0),
            design: Some(serde_json::json!({"dpi": 96, "language": "ENG"})),
            width: 7680,
            height: 4320,
        };
        let first = render_overlay_snapshot(&request).unwrap();
        assert!(first.ok, "{:?}", first.error);
        assert!(first.png_data_url.starts_with("data:image/png;base64,"));
        assert_eq!((first.width, first.height), (7680, 4320));
        let item = first.layout["items"].as_array().unwrap().iter().find(|i| i["id"] == "fov").unwrap();
        let r = |i: usize| item["rect"][i].as_f64().unwrap();
        let (x, y) = (r(0) + r(2) * 0.5, r(1) + r(3) * 0.1);
        let result = render_overlay_snapshot(&OverlaySnapshotRequest {
            design: Some(serde_json::json!({"dpi": 96, "gestures": [{"x":x,"y":y,"x2":x,"y2":y}]})),
            ..request
        }).unwrap();
        assert!(result.ok, "{:?}", result.error);
        assert_eq!(result.layout["state"]["lens"].as_f64(), Some(50.0));
        assert_eq!(result.layout["events"][0]["kind"], "change");
    }

    #[test]
    fn designer_tracks_in_game_theme_edits_without_resetting_on_incomplete_writes() {
        let dir = temp_dir("designer-theme");
        let plugins = dir.join("BSX/plugins");
        fs::create_dir_all(&plugins).unwrap();
        let ini = plugins.join("BSX.Overlay.dll.ini");
        assert_eq!(designer_theme(&dir), None);
        for (saved, expected) in [
            ("crimson", Some("crimson_dark")),
            ("obsidian_gold", Some("obsidian_gold")),
            ("high_contrast", Some("high_contrast")),
            ("slate", Some("slate_neutral")),
            ("obsid", None),
            ("", None),
        ] {
            fs::write(&ini, format!("[Other]\nTheme=gold\n[Overlay]\nTheme={saved}\n")).unwrap();
            assert_eq!(designer_theme(&dir), expected);
        }
        fs::remove_dir_all(dir).unwrap();
    }

    #[test]
    fn designer_reads_viewport_separately_from_window_and_tracks_scale() {
        let dir = temp_dir("designer-display");
        let primary = Some((2560, 1440, 120));
        let load = || designer_display(Some(&dir), primary);
        let plugins = dir.join("BSX/plugins");
        fs::create_dir_all(&plugins).unwrap();
        let hud = plugins.join("BSX.Overlay.hud.ini");
        let ini = plugins.join("BSX.Overlay.dll.ini");
        fs::write(&hud, "[Window]\nW=935.0\nH=1402.0\n").unwrap();
        let d = load();
        assert_eq!((d.width, d.height, d.dpi, d.scale, d.source), (2560, 1440, 120, 100, "monitor"));
        fs::write(&ini, "\u{feff}[overlay]\nUiScale=117\nTheme=obsidian_gold\nOverlayAlpha=88\n").unwrap();
        fs::write(dir.join("BSX/bsx.log"), "info  [BSX.Overlay] Overlay detached first present: dpi=144 swap=3440x1440 hr=0x00000000\nswap=1280x720").unwrap();
        let d = load();
        assert_eq!((d.width, d.height, d.dpi, d.scale, d.source), (3440, 1440, 144, 117, "game"));
        assert_eq!((d.theme, d.alpha), ("obsidian_gold", 88));
        fs::write(&hud, "[Viewport]\nWidth=3840\nHeight=2160\nDpi=192\n[Window]\nW=810\nH=640").unwrap();
        fs::write(&ini, "[Overlay]\nUiScale=auto\nTheme=highcontrast\n").unwrap();
        let d = load();
        assert_eq!((d.width, d.height, d.dpi, d.scale, d.theme), (3840, 2160, 192, 0, "high_contrast"));
        fs::write(&hud, "[Viewport]\nWidth=0\nHeight=1440\nDpi=144").unwrap();
        fs::write(dir.join("BSX/bsx.log"), "swap=5000x2000 dpi=144").unwrap();
        assert_eq!(load().source, "monitor");
        assert_eq!(designer_display(None, None).source, "default");
        fs::remove_dir_all(dir).unwrap();
    }

    #[test]
    fn parses_overlay_snap_stdout_and_cleans_up_temp_dir() {
        let ok_stdout = "\
init d3d11 warp\n\
BSX_OVERLAY_SNAP_JSON:{\"ok\":true,\"width\":1280,\"height\":720,\"out\":\"C:/tmp/out.png\",\"mode\":\"hub\",\"window_rect\":[12.5,24.0,920.0,620.0]}\n";
        let SnapMetadata { ok, width: w, height: h, rect, error: err, .. } = parse_overlay_snap_stdout(ok_stdout).unwrap();
        assert!(ok);
        assert_eq!((w, h), (1280, 720));
        assert_eq!(rect, [12.5, 24.0, 920.0, 620.0]);
        assert!(err.is_none());

        let fail_stdout = "BSX_OVERLAY_SNAP_JSON:{\"ok\":false,\"width\":0,\"height\":0,\"window_rect\":[0,0,0,0],\"error\":\"d3d11 init failed\"}\n";
        let SnapMetadata { ok: ok2, error: err2, .. } = parse_overlay_snap_stdout(fail_stdout).unwrap();
        assert!(!ok2);
        assert_eq!(err2.as_deref(), Some("d3d11 init failed"));

        assert!(parse_overlay_snap_stdout("no json marker\n").is_err());
        assert!(parse_overlay_snap_stdout("BSX_OVERLAY_SNAP_JSON:{bad\n").is_err());
        assert!(parse_overlay_snap_stdout("BSX_OVERLAY_SNAP_JSON:[]\n").is_err());

        assert_eq!(normalize_overlay_snap_theme("cdal_dark"), Some("crimson_dark"));
        assert_eq!(normalize_overlay_snap_theme("obsidian_gold"), Some("obsidian_gold"));
        assert_eq!(normalize_overlay_snap_theme("slate-flat"), Some("slate_neutral"));
        assert_eq!(normalize_overlay_snap_theme("high-contrast"), Some("high_contrast"));
        assert_eq!(normalize_overlay_snap_theme("unknown"), None);

        // RAII TempDirGuard cleans up directory on drop
        let guard_dir = temp_dir("snap-guard");
        fs::write(guard_dir.join("panels.json"), b"{}").unwrap();
        assert!(guard_dir.is_dir());
        {
            let _g = TempDirGuard(guard_dir.clone());
            assert!(guard_dir.join("panels.json").is_file());
        }
        assert!(!guard_dir.exists());

        // Candidate discovery finds fake binary in SDK folder
        let fake_sdk = temp_dir("snap-sdk");
        let exe_name = if cfg!(windows) { "bsx-overlay-snap.exe" } else { "bsx-overlay-snap" };
        let fake_bin = fake_sdk.join("bsx").join("bin").join(exe_name);
        fs::create_dir_all(fake_bin.parent().unwrap()).unwrap();
        fs::write(&fake_bin, b"stub").unwrap();
        let cands = find_overlay_snap_candidates(Some(&fake_sdk));
        assert!(cands.iter().any(|p| p == &fake_bin));
        let _ = fs::remove_dir_all(&fake_sdk);

        // Request validation rejects bad mode and traversal owner
        let bad_mode_req = OverlaySnapshotRequest {
            owner: "crimson_frame".into(),
            mode: "bogus".into(),
            panels_json: "{}".into(),
            skin_json: None,
            custom_ui_json: None,
            active_panel_id: None,
            game_dir: None,
            mod_dir: None,
            sdk_dir: None,
            theme: None,
            ui_scale: None,
            design: None,
            width: 1280,
            height: 720,
        };
        assert!(render_overlay_snapshot(&bad_mode_req).is_err());

        let bad_owner_req = OverlaySnapshotRequest {
            owner: "../escape".into(),
            mode: "hub".into(),
            ..bad_mode_req
        };
        assert!(render_overlay_snapshot(&bad_owner_req).is_err());
    }
}
