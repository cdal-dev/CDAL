//! "Port it with an AI agent": a working copy of the mod's source to port in, so the author's original folder
//! never changes, and finding the agent's command line on this PC.
use std::path::{Path, PathBuf};

use crate::i18n::tr;

/// Folders that are build output or editor state, not source. They are left out of the copy.
const SKIP: &[&str] = &[
    ".vs",
    ".vscode",
    ".idea",
    "build",
    "out",
    "bin",
    "obj",
    "x64",
    "x86",
    "Debug",
    "Release",
    "target",
    "node_modules",
];
/// Stop copying past this many files or bytes: a source folder this big is the wrong folder.
const MAX_FILES: usize = 50_000;
const MAX_BYTES: u64 = 2 * 1024 * 1024 * 1024;

/// What `make` did.
#[derive(Debug, Clone, serde::Serialize)]
pub struct WorkCopy {
    /// The new folder, next to the original: `<name>-cdal`, or `<name>-cdal-2` and so on when that exists.
    pub folder: PathBuf,
    pub files: usize,
    pub bytes: u64,
    /// Relative paths skipped during copy (symlinks or unreadable/non-regular entries).
    #[serde(default)]
    pub skipped: Vec<String>,
}

/// The first free `<name>-cdal[-N]` folder next to `src`.
pub fn target_for(src: &Path) -> Result<PathBuf, String> {
    // "." and "sub\\.." have no name of their own.
    let mut src = std::path::absolute(src).map_err(|e| e.to_string())?;
    if src.file_name().is_none() {
        src = src.canonicalize().map_err(|e| e.to_string())?;
    }
    let parent = src.parent().ok_or_else(|| tr("The mod folder has no parent folder to put the copy in.", &[]))?;
    let name = src
        .file_name()
        .ok_or_else(|| tr("The mod folder has no name.", &[]))?
        .to_string_lossy()
        .to_string();
    for n in 1..1000 {
        let cand = parent.join(if n == 1 {
            format!("{name}-cdal")
        } else {
            format!("{name}-cdal-{n}")
        });
        if !cand.exists() {
            return Ok(cand);
        }
    }
    Err(tr("Too many {name}-cdal copies next to the mod folder: delete old ones.", &[("name", name)]))
}

/// Copies `src` to a new folder next to it (see [`target_for`]), leaving out build output, then writes
/// `extra` files (name, text) into the copy. The original is only read. Symbolic links are not followed.
pub fn make(src: &Path, extra: &[(String, String)]) -> Result<WorkCopy, String> {
    make_with(src, extra, &[])
}

/// [`make`], plus other folders copied into the copy: `parts` is (path in the copy, such as `parts/core`, source
/// folder). A mod that carries another program gets that program's source this way, so both are ported in one job.
pub fn make_with(src: &Path, extra: &[(String, String)], parts: &[(String, PathBuf)]) -> Result<WorkCopy, String> {
    if !src.is_dir() {
        return Err(tr("{folder} isn't a folder", &[("folder", src.display().to_string())]));
    }
    let dest = target_for(src)?;
    let mut out = WorkCopy {
        folder: dest.clone(),
        files: 0,
        bytes: 0,
        skipped: vec![],
    };
    let mut r = copy_dir(src, &dest, &mut out);
    for (to, from) in parts {
        if r.is_err() {
            break;
        }
        if to.split('/').any(|c| c.is_empty() || c == ".." || c.contains('\\')) {
            r = Err(format!("bad folder name {to:?}"));
        } else if !from.is_dir() {
            r = Err(tr("{folder} isn't a folder", &[("folder", from.display().to_string())]));
        } else if from.starts_with(src) || src.starts_with(from) {
            // Already in the copy (a part inside the mod's folder), or the mod inside it: nothing to add.
            continue;
        } else {
            r = copy_dir(from, &dest.join(to), &mut out);
        }
    }
    if let Err(e) = r {
        let _ = std::fs::remove_dir_all(&dest);
        return Err(e);
    }
    for (name, text) in extra {
        // Only plain file names: nothing written outside the copy.
        if name.contains(['/', '\\']) || name.starts_with('.') || name.is_empty() {
            return Err(format!("bad file name {name:?}"));
        }
        std::fs::write(dest.join(name), text).map_err(|e| tr("Couldn't write {file} into the copy: {error}", &[("file", name.clone()), ("error", e.to_string())]))?;
    }
    Ok(out)
}

fn copy_regular_file(src: &Path, dst: &Path, len: u64, out: &mut WorkCopy) -> Result<(), String> {
    out.files += 1;
    out.bytes += len;
    if out.files > MAX_FILES || out.bytes > MAX_BYTES {
        return Err(tr(
            "The folder is too big to copy (over 50,000 files or 2 GB). Choose the folder with just the mod's source.",
            &[],
        ));
    }
    std::fs::copy(src, dst)
        .map(|_| ())
        .map_err(|e| tr("Couldn't copy {file}: {error}", &[("file", src.display().to_string()), ("error", e.to_string())]))
}

fn copy_dir(from: &Path, to: &Path, out: &mut WorkCopy) -> Result<(), String> {
    std::fs::create_dir_all(to).map_err(|e| tr("Couldn't make {folder}: {error}", &[("folder", to.display().to_string()), ("error", e.to_string())]))?;
    let rd = std::fs::read_dir(from).map_err(|e| tr("Couldn't read {file}: {error}", &[("file", from.display().to_string()), ("error", e.to_string())]))?;
    for entry in rd {
        let entry = entry.map_err(|e| tr("Couldn't read {file}: {error}", &[("file", from.display().to_string()), ("error", e.to_string())]))?;
        let ft = entry.file_type().map_err(|e| e.to_string())?;
        let name = entry.file_name();
        let src = entry.path();
        let dst = to.join(&name);
        let rel = dst
            .strip_prefix(&out.folder)
            .unwrap_or(&dst)
            .to_string_lossy()
            .replace('\\', "/");
        if ft.is_symlink() {
            out.skipped.push(rel);
            continue;
        }
        if ft.is_dir() {
            if SKIP.iter().any(|s| name.to_string_lossy().eq_ignore_ascii_case(s)) {
                continue;
            }
            copy_dir(&src, &dst, out)?;
        } else if ft.is_file() {
            copy_regular_file(&src, &dst, entry.metadata().map(|m| m.len()).unwrap_or(0), out)?;
        } else {
            // Windows NTFS reparse points / OneDrive Files On-Demand cloud placeholders have !is_symlink(),
            // and may report !is_file() / !is_dir() on DirEntry::file_type().
            match std::fs::metadata(&src) {
                Ok(md) if md.is_file() => copy_regular_file(&src, &dst, md.len(), out)?,
                Ok(md) if md.is_dir() => {
                    if !SKIP.iter().any(|s| name.to_string_lossy().eq_ignore_ascii_case(s)) {
                        copy_dir(&src, &dst, out)?;
                    }
                }
                _ => out.skipped.push(rel),
            }
        }
    }
    Ok(())
}

/// The full path of a command on PATH (on Windows also trying .exe, .cmd and .bat), or None.
pub fn find_on_path(cmd: &str) -> Option<PathBuf> {
    let path = std::env::var_os("PATH")?;
    let exts: &[&str] = if cfg!(windows) { &[".exe", ".cmd", ".bat", ""] } else { &[""] };
    for dir in std::env::split_paths(&path) {
        for ext in exts {
            let p = dir.join(format!("{cmd}{ext}"));
            if p.is_file() {
                return Some(p);
            }
        }
    }
    None
}

/// An AI coding agent Studio can start in the work copy.
#[derive(Debug, Clone, serde::Serialize)]
pub struct Agent {
    /// claude, codex, cursor or code.
    pub id: String,
    pub name: String,
    /// Where its command is.
    pub path: PathBuf,
    /// true: a terminal agent started with the prompt. false: an editor opened on the copy, where the author
    /// pastes the prompt into its AI chat.
    pub terminal: bool,
}

const AGENTS: &[(&str, &str, bool)] = &[
    ("claude", "Claude Code", true),
    ("codex", "Codex CLI", true),
    ("cursor", "Cursor", false),
    ("code", "VS Code (Copilot)", false),
];

/// An agent's command: on PATH, or where its installers put it.
pub fn find_agent(cmd: &str) -> Option<PathBuf> {
    if let Some(p) = find_on_path(cmd) {
        return Some(p);
    }
    let home = std::env::var_os(if cfg!(windows) { "USERPROFILE" } else { "HOME" }).map(PathBuf::from);
    let mut cands = Vec::new();
    if let Some(h) = &home {
        cands.push(h.join(".local").join("bin").join(if cfg!(windows) {
            format!("{cmd}.exe")
        } else {
            cmd.to_string()
        }));
    }
    if cfg!(windows) {
        if let Some(app) = std::env::var_os("APPDATA").map(PathBuf::from) {
            cands.push(app.join("npm").join(format!("{cmd}.cmd")));
        }
        if let Some(local) = std::env::var_os("LOCALAPPDATA").map(PathBuf::from) {
            let progs = local.join("Programs");
            match cmd {
                "cursor" => cands.push(
                    progs
                        .join("cursor")
                        .join("resources")
                        .join("app")
                        .join("bin")
                        .join("cursor.cmd"),
                ),
                "code" => cands.push(progs.join("Microsoft VS Code").join("bin").join("code.cmd")),
                _ => {}
            }
        }
    }
    cands.into_iter().find(|p| p.is_file())
}

/// The agents installed on this PC, in Studio's order.
pub fn agents() -> Vec<Agent> {
    AGENTS
        .iter()
        .filter_map(|(id, name, terminal)| {
            find_agent(id).map(|path| Agent {
                id: id.to_string(),
                name: name.to_string(),
                path,
                terminal: *terminal,
            })
        })
        .collect()
}

/// Claude Code's `claude` command, if it's installed.
pub fn find_claude() -> Option<PathBuf> {
    find_agent("claude")
}

/// What the agent is asked to do first: everything else is in the prompt file Studio saved in the folder.
pub const AGENT_KICKOFF: &str =
    "Read cdal-agent-prompt.txt in this folder and do what it says. The plan is in cdal-port-plan.md and the per-feature code in cdal-port-features.cpp.";

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_parts_source_goes_into_parts() {
        let root = std::env::temp_dir().join(format!("cdal-workcopy-parts-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&root);
        let (src, core) = (root.join("Ui"), root.join("CoreSrc"));
        std::fs::create_dir_all(src.join("src")).unwrap();
        std::fs::create_dir_all(core.join("src")).unwrap();
        std::fs::write(src.join("src/main.cpp"), "int x;").unwrap();
        std::fs::write(core.join("src/core.cpp"), "int y;").unwrap();
        let a = make_with(&src, &[], &[("parts/core".into(), core.clone()), ("parts/inside".into(), src.join("src"))]).unwrap();
        assert!(a.folder.join("parts/core/src/core.cpp").is_file());
        assert!(!a.folder.join("parts/inside").exists(), "a part inside the mod's folder is in the copy already");
        assert!(make_with(&src, &[], &[("../x".into(), core)]).is_err());
        std::fs::remove_dir_all(&root).ok();
    }

    #[test]
    fn copies_source_and_skips_build_output() {
        let root = std::env::temp_dir().join(format!("cdal-workcopy-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&root);
        let src = root.join("MyMod");
        std::fs::create_dir_all(src.join("src")).unwrap();
        std::fs::create_dir_all(src.join("build")).unwrap();
        std::fs::create_dir_all(src.join(".git")).unwrap();
        std::fs::write(src.join("src/main.cpp"), "int x;").unwrap();
        std::fs::write(src.join("build/out.obj"), "junk").unwrap();
        std::fs::write(src.join(".git/HEAD"), "ref").unwrap();

        let a = make(&src, &[("cdal-agent-prompt.txt".into(), "hi".into())]).unwrap();
        assert_eq!(a.folder, root.join("MyMod-cdal"));
        assert!(a.folder.join("src/main.cpp").is_file());
        assert!(
            a.folder.join(".git/HEAD").is_file(),
            "git history comes along, so the agent's changes show as a diff"
        );
        assert!(!a.folder.join("build").exists());
        assert_eq!(std::fs::read_to_string(a.folder.join("cdal-agent-prompt.txt")).unwrap(), "hi");
        assert!(!src.join("cdal-agent-prompt.txt").exists(), "the original is never written");

        let b = make(&src, &[]).unwrap();
        assert_eq!(b.folder, root.join("MyMod-cdal-2"));

        // Media files such as source/videos/*.mp4 are copied intact and skipped stays empty.
        std::fs::create_dir_all(src.join("source/videos")).unwrap();
        std::fs::write(src.join("source/videos/intro.mp4"), b"mp4data").unwrap();
        let c = make(&src, &[]).unwrap();
        assert_eq!(c.folder, root.join("MyMod-cdal-3"));
        assert_eq!(std::fs::read(c.folder.join("source/videos/intro.mp4")).unwrap(), b"mp4data");
        assert!(c.skipped.is_empty(), "{:?}", c.skipped);
        assert!(make(&src, &[("../x".into(), String::new())]).is_err());
        let _ = std::fs::remove_dir_all(&root);
    }
}
