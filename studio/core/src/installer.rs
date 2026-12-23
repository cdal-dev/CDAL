//! Installs, updates and removes CDAL and BSX. `tools/update-data.ps1` does the work, the same script players
//! run as `Update CDAL.cmd`: this runs it and passes on its progress lines (docs/maintainers/MAINTAINING.md,
//! "Progress lines of the updater"). Windows only, like the script.

use std::collections::VecDeque;
use std::io::{BufRead, BufReader, Read};
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};
use std::sync::{Mutex, TryLockError};

use serde::{Deserialize, Deserializer, Serialize};

use crate::doctor::EXE;
use crate::i18n::tr;

/// The updater from when Studio was built, for a game that has none yet or one without progress lines.
const BUNDLED: &str = include_str!("../../../tools/update-data.ps1");
const PREFIX: &str = "CDAL-PROGRESS ";
/// The format of the progress lines this reads.
const FORMAT: u32 = 1;

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum Action {
    /// Only say whether something newer is out.
    Check,
    /// Install or update CDAL and its data, and BSX when it is installed. `bsx` also installs BSX.
    Install { bsx: bool },
    /// Like `Install`, and downloads the data again. Puts back a missing cdal.dll and changed BSX files.
    Repair { bsx: bool },
    /// Remove CDAL and BSX, or with `bsx_only` just BSX. Scripts and settings stay unless `delete_user_files`.
    Uninstall { bsx_only: bool, delete_user_files: bool },
    /// The Windows task that keeps the game data current. `no_window` runs it without a PowerShell window,
    /// every 2, 6 or 24 `hours`.
    AutoUpdate { on: bool, no_window: bool, hours: u32 },
    /// Add the data for one game version, "1.0.0.3663", also when another version is installed.
    DataFor { build: String },
}

impl Action {
    fn args(self) -> Vec<String> {
        let install = |bsx| if bsx { vec!["-Yes", "-AddBsx"] } else { vec!["-Yes"] };
        let args = match self {
            Action::DataFor { build } => return vec!["-DataFor".into(), build],
            Action::Check => vec!["-Check"],
            Action::Install { bsx } => install(bsx),
            Action::Repair { bsx } => [install(bsx), vec!["-Force"]].concat(),
            Action::Uninstall { bsx_only, delete_user_files } => {
                let mut v = vec![if bsx_only { "-UninstallBsx" } else { "-UninstallCdal" }, "-Yes"];
                if delete_user_files {
                    v.push("-DeleteUserFiles");
                }
                v
            }
            Action::AutoUpdate { on: true, no_window, hours } => {
                let mut v = vec!["-Install".to_string(), "-EveryHours".into(), hours.to_string()];
                if no_window {
                    v.push("-NoWindow".into());
                }
                return v;
            }
            Action::AutoUpdate { on: false, .. } => vec!["-Uninstall"],
        };
        args.into_iter().map(str::to_string).collect()
    }
}

/// What the updater is doing now: `check`, `download`, `install` or `remove`, and the file or part.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct Step {
    pub step: String,
    #[serde(default)]
    pub detail: String,
}

/// How a run ended. The fields are the updater's; its guide lists the values.
#[derive(Debug, Clone, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct Outcome {
    pub code: i32,
    pub status: String,
    #[serde(deserialize_with = "text")]
    pub reason: String,
    /// English, for a log or when `reason` says too little.
    #[serde(deserialize_with = "text")]
    pub message: String,
    #[serde(deserialize_with = "list")]
    pub changed: Vec<String>,
    pub installed: Option<String>,
    pub newest: Option<String>,
    #[serde(deserialize_with = "list")]
    pub kept: Vec<String>,
    #[serde(deserialize_with = "text")]
    pub data_pending: String,
}

fn text<'de, D: Deserializer<'de>>(d: D) -> Result<String, D::Error> {
    Ok(Option::deserialize(d)?.unwrap_or_default())
}

/// PowerShell can write a list as null or, with one entry, as that entry.
fn list<'de, D: Deserializer<'de>>(d: D) -> Result<Vec<String>, D::Error> {
    #[derive(Deserialize)]
    #[serde(untagged)]
    enum Any {
        Many(Vec<String>),
        One(String),
    }
    Ok(match Option::deserialize(d)? {
        Some(Any::Many(v)) => v,
        Some(Any::One(s)) => vec![s],
        None => vec![],
    })
}

enum Line {
    Step(Step),
    Result(Outcome),
    /// Text for people.
    Other,
    /// A format this Studio doesn't know.
    Newer,
}

fn parse(line: &str) -> Line {
    let Some(v) = line.strip_prefix(PREFIX).and_then(|j| serde_json::from_str::<serde_json::Value>(j).ok()) else {
        return Line::Other;
    };
    if v["v"] != FORMAT {
        return Line::Newer;
    }
    match v["event"].as_str() {
        Some("step") => serde_json::from_value(v).map_or(Line::Other, Line::Step),
        Some("result") => serde_json::from_value(v).map_or(Line::Other, Line::Result),
        _ => Line::Other,
    }
}

/// A program that runs without a console window.
fn hidden(program: impl AsRef<std::ffi::OsStr>) -> Command {
    #[allow(unused_mut)]
    let mut c = Command::new(program);
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        c.creation_flags(0x0800_0000);
    }
    c
}

/// A program from Windows' own folder, so a file with its name elsewhere is never run.
fn system32(rel: &str) -> PathBuf {
    let root = std::env::var_os("SystemRoot").unwrap_or_else(|| "C:\\Windows".into());
    PathBuf::from(root).join("System32").join(rel)
}

/// Whether the game in `bin64` runs. Another copy of it doesn't count, as in the updater.
pub fn game_running(bin64: &Path) -> bool {
    let needle = format!("\"{}\"", EXE.to_ascii_lowercase());
    match hidden(system32("tasklist.exe"))
        .args(["/FI", &format!("IMAGENAME eq {EXE}"), "/FO", "CSV", "/NH"])
        .output()
    {
        Ok(o) if o.status.success() => {
            if !String::from_utf8_lossy(&o.stdout).to_ascii_lowercase().contains(&needle) {
                return false;
            }
            // A game process is running somewhere; check whether it is this copy (default true if access denied).
            in_use(&bin64.join(EXE)).unwrap_or(true)
        }
        _ => in_use(&bin64.join(EXE)).unwrap_or(false),
    }
}

/// Whether a program runs from this file: Windows then refuses to open it for writing. Writes nothing.
fn in_use(exe: &Path) -> Option<bool> {
    const ERROR_SHARING_VIOLATION: i32 = 32;
    match std::fs::OpenOptions::new().write(true).open(exe) {
        Ok(_) => Some(false),
        Err(e) if e.raw_os_error() == Some(ERROR_SHARING_VIOLATION) => Some(true),
        Err(_) => None,
    }
}

/// How the updater's Windows task runs.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct AutoUpdate {
    pub no_window: bool,
    pub hours: u32,
}

/// The updater's Windows task, when it is on.
pub fn auto_update() -> Option<AutoUpdate> {
    let out = hidden(system32("schtasks.exe")).args(["/Query", "/TN", "CDAL data update", "/XML"]).output();
    out.ok().filter(|o| o.status.success()).map(|o| parse_task(&o.stdout))
}

/// Reads the task's XML, which may be UTF-16. A daily task has no interval.
fn parse_task(xml: &[u8]) -> AutoUpdate {
    let ascii: Vec<u8> = xml.iter().copied().filter(|b| *b != 0).collect();
    let xml = String::from_utf8_lossy(&ascii);
    let interval = xml.split_once("<Interval>PT").and_then(|(_, r)| r.split_once("</Interval>")).map_or("", |(i, _)| i);
    let hours = match (interval.strip_suffix('H'), interval.strip_suffix('M')) {
        (Some(h), _) => h.parse().unwrap_or(2),
        (_, Some(m)) => m.parse::<u32>().map_or(2, |m| m / 60),
        _ => 24,
    };
    AutoUpdate { no_window: xml.contains("--headless"), hours }
}

/// The updater to run: the game's own when it has everything Studio needs, as it may be newer than Studio;
/// otherwise the one Studio carries, written to `dir`.
fn script(bin64: &Path, dir: &Path) -> std::io::Result<PathBuf> {
    let own = bin64.join("CDAL").join("update-data.ps1");
    let needs = ["CDAL-PROGRESS", "$AddBsx", "$UninstallCdal", "$UninstallBsx", "$DeleteUserFiles", "$DataFor", "data_pending", "$NoWindow", "$EveryHours"];
    if std::fs::read_to_string(&own).is_ok_and(|t| needs.iter().all(|n| t.contains(n))) {
        return Ok(own);
    }
    std::fs::create_dir_all(dir)?;
    let p = dir.join("update-data.ps1");
    std::fs::write(&p, BUNDLED)?;
    Ok(p)
}

/// Runs the updater for the game in `bin64`, calls `on` for each step and returns how it ended. An `Err` is a
/// run that gave no result; one that stopped for a reason is an `Outcome` with that reason.
pub fn run(bin64: &Path, action: Action, on: impl FnMut(&Step)) -> Result<Outcome, String> {
    static ONE: Mutex<()> = Mutex::new(());
    let _one = match ONE.try_lock() {
        Err(TryLockError::WouldBlock) => return Err(tr("Studio is still installing or removing CDAL. Wait until that is done.", &[])),
        Err(TryLockError::Poisoned(p)) => p.into_inner(),
        Ok(g) => g,
    };
    let root = bin64.parent().filter(|_| bin64.join(EXE).is_file()).ok_or_else(|| {
        tr("{folder} has no {exe}.", &[("folder", bin64.display().to_string()), ("exe", EXE.to_string())])
    })?;
    if matches!(action, Action::AutoUpdate { on: true, .. }) && !bin64.join("CDAL").join("update-data.ps1").is_file() {
        return Err(tr("Install CDAL first before turning automatic updates on.", &[]));
    }
    // Its own folder each time, so nothing but Studio has put a file there.
    let nanos = std::time::SystemTime::now().duration_since(std::time::UNIX_EPOCH).map_or(0, |d| d.as_nanos());
    let dir = std::env::temp_dir().join(format!("cdal-studio-updater-{}-{nanos}", std::process::id()));
    let r = script(bin64, &dir)
        .map_err(|e| tr("Couldn't write {file}: {error}", &[("file", dir.display().to_string()), ("error", e.to_string())]))
        .and_then(|s| run_script(&s, root, action, on));
    let _ = std::fs::remove_dir_all(&dir);
    r
}

fn run_script(script: &Path, root: &Path, action: Action, mut on: impl FnMut(&Step)) -> Result<Outcome, String> {
    let mut child = hidden(system32("WindowsPowerShell\\v1.0\\powershell.exe"))
        .args(["-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File"])
        .arg(script)
        .arg("-GameDir")
        .arg(root)
        .args(["-NoPause", "-Progress"])
        .args(action.args())
        // Not the game's folder: a program's current folder can't be removed.
        .current_dir(std::env::temp_dir())
        .stdin(Stdio::null())
        .stdout(Stdio::piped())
        .stderr(Stdio::piped())
        .spawn()
        .map_err(|e| tr("Couldn't start Windows PowerShell ({error}).", &[("error", e.to_string())]))?;
    let mut err = child.stderr.take();
    let errors = std::thread::spawn(move || {
        let mut b = Vec::new();
        if let Some(e) = err.as_mut() {
            let _ = e.read_to_end(&mut b);
        }
        String::from_utf8_lossy(&b).into_owned()
    });
    let (mut result, mut newer, mut last) = (None, false, VecDeque::new());
    if let Some(out) = child.stdout.take() {
        let mut out = BufReader::new(out);
        let mut line = Vec::new();
        while out.read_until(b'\n', &mut line).is_ok_and(|n| n > 0) {
            let s = String::from_utf8_lossy(&line).trim().to_string();
            line.clear();
            match parse(&s) {
                Line::Step(s) => on(&s),
                Line::Result(r) => result = Some(r),
                Line::Newer => newer = true,
                Line::Other if !s.is_empty() => {
                    last.push_back(s);
                    if last.len() > 4 {
                        last.pop_front();
                    }
                }
                Line::Other => {}
            }
        }
    }
    let exit = child.wait().map_err(|e| e.to_string())?;
    let errors = errors.join().unwrap_or_default();
    if let Some(r) = result {
        return Ok(r);
    }
    if newer {
        return Err(tr("The CDAL in your game is newer than this Studio. Update Studio, or run Update CDAL.cmd in bin64\\CDAL.", &[]));
    }
    last.extend(errors.lines().map(str::trim).find(|l| !l.is_empty()).map(str::to_string));
    let said = if last.is_empty() { exit.to_string() } else { last.into_iter().collect::<Vec<_>>().join(" ") };
    Err(tr("The CDAL updater stopped without a result: {error}", &[("error", said)]))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn reads_progress_lines() {
        let Line::Step(s) = parse(r#"CDAL-PROGRESS {"v":1,"event":"step","step":"download","detail":"CDAL-v0.9.2.zip"}"#) else { panic!() };
        assert_eq!((s.step.as_str(), s.detail.as_str()), ("download", "CDAL-v0.9.2.zip"));
        let Line::Result(r) = parse(
            r#"CDAL-PROGRESS {"v":1,"event":"result","code":0,"status":"done","reason":"data-checking","message":null,"changed":["cdal","bsx"],"installed":"v0.9.2","newest":null,"kept":"CDAL\\packs","data_pending":"checking","later":[1]}"#,
        ) else { panic!() };
        assert_eq!((r.code, r.status.as_str(), r.reason.as_str(), r.message.as_str()), (0, "done", "data-checking", ""));
        assert_eq!(r.changed, ["cdal", "bsx"]);
        assert_eq!(r.kept, ["CDAL\\packs"]);
        assert_eq!((r.installed.as_deref(), r.newest, r.data_pending.as_str()), (Some("v0.9.2"), None, "checking"));
        assert!(matches!(parse("Downloading CDAL-PROGRESS {}"), Line::Other));
        assert!(matches!(parse("CDAL-PROGRESS {broken"), Line::Other));
        assert!(matches!(parse(r#"CDAL-PROGRESS {"v":2,"event":"result","code":0}"#), Line::Newer));
    }

    #[test]
    fn reads_how_the_task_runs() {
        let shown = "<Interval>PT2H</Interval><Command>powershell.exe</Command><Arguments>-WindowStyle Hidden</Arguments>";
        assert_eq!(parse_task(shown.as_bytes()), AutoUpdate { no_window: false, hours: 2 });
        assert_eq!(parse_task(b"<Interval>PT360M</Interval>").hours, 6);
        let hidden = "<ScheduleByDay/><Command>conhost.exe</Command><Arguments>--headless powershell</Arguments>";
        let utf16: Vec<u8> = hidden.encode_utf16().flat_map(u16::to_le_bytes).collect();
        for xml in [hidden.as_bytes(), &utf16] {
            assert_eq!(parse_task(xml), AutoUpdate { no_window: true, hours: 24 });
        }
    }

    #[test]
    fn the_carried_updater_has_every_option_studio_uses() {
        let bsx = [true, false];
        let data_for = Action::DataFor { build: "1.0.0.1".into() };
        assert_eq!(data_for.clone().args(), ["-DataFor", "1.0.0.1"]);
        let auto = |on, no_window| Action::AutoUpdate { on, no_window, hours: 6 };
        assert_eq!(auto(true, true).args(), ["-Install", "-EveryHours", "6", "-NoWindow"]);
        let all = [Action::Check, auto(true, false), auto(true, true), auto(false, false), data_for]
            .into_iter()
            .chain(bsx.map(|bsx| Action::Install { bsx }))
            .chain(bsx.map(|bsx| Action::Repair { bsx }))
            .chain(bsx.map(|b| Action::Uninstall { bsx_only: b, delete_user_files: true }));
        let always = ["-GameDir", "-NoPause", "-Progress"].map(str::to_string);
        for a in all.flat_map(Action::args).chain(always).filter(|a| a.starts_with('-')) {
            assert!(BUNDLED.contains(&format!("${},", &a[1..])) || BUNDLED.contains(&format!("]${} ", &a[1..])), "{a}");
        }
    }

    #[cfg(windows)]
    #[test]
    fn sees_a_program_that_runs_from_its_file() {
        let exe = std::env::temp_dir().join(format!("studio-in-use-{}.exe", std::process::id()));
        std::fs::copy(system32("ping.exe"), &exe).unwrap();
        let before = std::fs::read(&exe).unwrap();
        assert_eq!(in_use(&exe), Some(false));
        let mut child = hidden(&exe).args(["-n", "30", "127.0.0.1"]).stdout(Stdio::null()).spawn().unwrap();
        let running = in_use(&exe);
        child.kill().unwrap();
        child.wait().unwrap();
        assert_eq!(running, Some(true));
        assert_eq!(std::fs::read(&exe).unwrap(), before);
        std::fs::remove_file(exe).ok();
    }

    #[cfg(windows)]
    #[test]
    fn runs_the_games_updater_or_the_carried_one() {
        let root = std::env::temp_dir().join(format!("studio inst \u{e4}\u{97d3} {}", std::process::id()));
        let _ = std::fs::remove_dir_all(&root);
        let bin = root.join("bin64");
        std::fs::create_dir_all(bin.join("CDAL")).unwrap();
        assert!(run(&bin, Action::Check, |_| {}).is_err(), "no game there");
        std::fs::write(bin.join(EXE), b"MZ").unwrap();
        // Auto-update cannot point at a temporary bundled script before CDAL is installed.
        assert!(
            run(&bin, Action::AutoUpdate { on: true, no_window: false, hours: 2 }, |_| {}).is_err(),
            "auto-update requires installed update-data.ps1"
        );

        let own = bin.join("CDAL").join("update-data.ps1");
        let tmp = root.join("tmp");
        std::fs::write(&own, "# an old updater, without progress lines").unwrap();
        assert_eq!(std::fs::read_to_string(script(&bin, &tmp).unwrap()).unwrap(), BUNDLED);

        // One that has it all is used as it is. This one says what it was given.
        let fake = r#"param([string]$GameDir, [switch]$NoPause, [switch]$Progress, [switch]$Yes, [switch]$AddBsx, [switch]$UninstallCdal, [switch]$UninstallBsx, [switch]$DeleteUserFiles, [string]$DataFor, [switch]$NoWindow, [int]$EveryHours, [switch]$Check)
# data_pending
if ($Check) { 'Something for people'; [Console]::Error.WriteLine('went wrong'); exit 1 }
'CDAL-PROGRESS {"v":1,"event":"step","step":"check","detail":"x"}'
$ok = (Test-Path -LiteralPath "$GameDir\bin64\CrimsonDesert.exe") -and $NoPause -and $Progress -and $Yes -and $AddBsx -and -not $UninstallCdal
'CDAL-PROGRESS {"v":1,"event":"result","code":3,"status":"stopped","reason":"' + $ok + '"}'
exit 3"#;
        std::fs::write(&own, fake).unwrap();
        assert_eq!(script(&bin, &tmp).unwrap(), own);
        let mut steps = vec![];
        let r = run(&bin, Action::Install { bsx: true }, |s| steps.push(s.step.clone())).unwrap();
        assert_eq!((r.code, r.status.as_str(), r.reason.as_str()), (3, "stopped", "True"));
        assert_eq!(steps, ["check"]);
        let e = run(&bin, Action::Check, |_| {}).unwrap_err();
        assert!(e.contains("Something for people") && e.contains("went wrong"), "{e}");
        std::fs::remove_dir_all(root).ok();
    }
}
