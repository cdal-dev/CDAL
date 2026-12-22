//! Reads CDAL/hooks.log, the log cdal.dll's hook manager writes (src/cdal_hooks.cpp `log()`):
//! `YYYY-MM-DD HH:MM:SS  <text>` per line.

use crate::i18n::tr;
use std::io::{Read, Seek, SeekFrom};
use std::path::Path;
use std::sync::OnceLock;

use regex::Regex;
use serde::Serialize;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize)]
#[serde(rename_all = "lowercase")]
pub enum Kind {
    Hook,
    Unhook,
    Patch,
    Unpatch,
    Refused,
    Foreign,
    Site,
    Crash,
    Note,
    Other,
}

#[derive(Debug, Clone, Serialize)]
pub struct Entry {
    pub time: String,
    pub kind: Kind,
    pub text: String,
    /// The mod that owns the hook, patch or refusal, when the line names one.
    pub owner: Option<String>,
    /// `exe+0x...` or the address the line is about.
    pub at: Option<String>,
    /// The chain after this change: owners in call order.
    pub chain: Vec<String>,
    /// For a refusal or a hook made outside CDAL: what it means and what to do, in plain words.
    #[serde(skip_serializing_if = "Option::is_none")]
    pub advice: Option<String>,
    /// The CDAL ID the line is about (`on id N`), when it names one.
    #[serde(skip_serializing_if = "Option::is_none")]
    pub id: Option<u32>,
}

/// What a refusal means for the author, from cdal.dll's reasons (src/cdal_hooks.cpp).
pub fn advice(kind: Kind, text: &str) -> Option<String> {
    let t = text.to_lowercase();
    let other = |pat: &str| -> Option<String> {
        let i = text.find(pat)? + pat.len();
        let rest = &text[i..];
        Some(rest.trim_end_matches(')').trim().to_string())
    };
    let a = match kind {
        Kind::Foreign => tr("{who} changed this place in the game without CDAL. CDAL chains on top of it, so both work, but CDAL can't order them or undo it cleanly. If you made that mod, port it to CDAL.", &[("who", (other("outside CDAL by ").map(|o| o.split(';').next().unwrap_or("").to_string()).unwrap_or_else(|| tr("Another mod", &[]))).to_string())]),
        Kind::Refused if text.starts_with("refused group ") => {
            tr("This feature installs its hooks and patches together or not at all, so none of them was placed and the feature is off. The end of the line names the one that failed.", &[])
        }
        Kind::Refused if t.contains("overlaps") || t.contains("would overlap") => {
            let who = other("(owner ").or_else(|| other(" by ")).unwrap_or_else(|| tr("another mod", &[]));
            tr("Conflict with {who}: two mods can't write over the same game bytes, so CDAL refused the later one and kept the game safe. Hook the same function through CDAL instead of patching inside it (both hooks then run in a chain), or patch a different place.", &[("who", (who).to_string())])
        }
        Kind::Refused if t.contains("database unavailable") => {
            tr("CDAL's data for this game build isn't installed, so no ID has an address. Players run Update CDAL.cmd in bin64\\CDAL; on Set up, Studio shows whether the data matches.", &[])
        }
        Kind::Refused if t.contains("not a ") && t.contains(" target") => {
            tr("The mod used the wrong kind of ID for this call, for example a data ID with FunctionHook. Fix the mod's code: the ID browser shows each ID's kind.", &[])
        }
        Kind::Refused if t.contains("unknown id") || t.contains("no id ") || t.contains("not in the database") => {
            tr("This ID isn't in the installed CDAL. The mod needs a newer CDAL: install the latest release.", &[])
        }
        Kind::Refused if t.contains("can't be moved") || t.contains("jumps to") || t.contains("can't hook") => {
            tr("The first instructions at this address can't be moved aside for a hook. Hook a nearby instruction with a mid hook instead (PORTING.md has the recipe).", &[])
        }
        Kind::Refused if t.contains("owner") && t.contains("required") => {
            tr("The mod didn't give an owner name. Pass {\"Mod Name\", 0} as the hook options.", &[])
        }
        Kind::Refused if t.contains(" on id ") => {
            tr("This ID has no address on this game build, so that feature is off. That's expected right after a game update, until CDAL's data catches up; the mod should log the missing ID and keep its other features. The ID browser shows its status on every build.", &[])
        }
        Kind::Refused => tr("CDAL couldn't place this hook or patch, and left the game unchanged there. The reason is at the end of the line.", &[]),
        _ => return None,
    };
    Some(a)
}

struct Res {
    line: Regex,
    owner_eq: Regex,
    refused_for: Regex,
    group_for: Regex,
    at: Regex,
    foreign: Regex,
}

fn res() -> &'static Res {
    static R: OnceLock<Res> = OnceLock::new();
    R.get_or_init(|| Res {
        line: Regex::new(r"^(\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2})  (.*)$").unwrap(),
        owner_eq: Regex::new(r" owner=(.+?) priority=-?\d+").unwrap(),
        refused_for: Regex::new(r"^refused .*? for (.+?): ").unwrap(),
        group_for: Regex::new(r#"^(?:refused )?group ".+?" for (.+?): "#).unwrap(),
        at: Regex::new(r"\b(exe\+0x[0-9A-Fa-f]+|0x[0-9A-Fa-f]{6,})").unwrap(),
        foreign: Regex::new(r"already hooked outside CDAL by (.+?); ").unwrap(),
    })
}

pub fn parse_line(line: &str) -> Option<Entry> {
    let r = res();
    let c = r.line.captures(line.trim_end_matches(['\r', '\n']))?;
    let time = c[1].to_string();
    let text = c[2].to_string();
    let kind = if text.starts_with("hook ") {
        Kind::Hook
    } else if text.starts_with("unhook ") {
        Kind::Unhook
    } else if text.starts_with("patch ") {
        Kind::Patch
    } else if text.starts_with("unpatch ") {
        Kind::Unpatch
    } else if text.starts_with("refused ") {
        Kind::Refused
    } else if text.contains("outside CDAL") {
        Kind::Foreign
    } else if text.starts_with("site ") {
        Kind::Site
    } else if text.starts_with("crash notes") {
        Kind::Crash
    } else if text.starts_with("note:") {
        Kind::Note
    } else {
        Kind::Other
    };
    let owner = r
        .owner_eq
        .captures(&text)
        .or_else(|| r.group_for.captures(&text))
        .or_else(|| r.refused_for.captures(&text))
        .or_else(|| r.foreign.captures(&text))
        .map(|c| c[1].to_string());
    let at = r.at.captures(&text).map(|c| c[1].to_string());
    let chain = text
        .split_once("; chain: ")
        .map(|(_, ch)| {
            ch.split(" > ")
                .filter(|s| !s.starts_with("(empty"))
                .map(|s| s.split('(').next().unwrap_or(s).trim().to_string())
                .collect()
        })
        .unwrap_or_default();
    let id = text
        .split_once(" on id ")
        .and_then(|(_, r)| r.split(|c: char| !c.is_ascii_digit()).next())
        .and_then(|n| n.parse().ok());
    Some(Entry {
        advice: advice(kind, &text),
        time,
        kind,
        text,
        owner,
        at,
        chain,
        id,
    })
}

pub fn parse(text: &str) -> Vec<Entry> {
    text.lines().filter_map(parse_line).collect()
}

/// The most a first read takes from a long log (older lines are skipped), and the most one read takes.
pub const FIRST_READ_MAX: u64 = 2 << 20;
pub const READ_MAX: u64 = 8 << 20;

/// One read of the log.
#[derive(Debug, Clone, Serialize)]
pub struct Chunk {
    pub entries: Vec<Entry>,
    /// Where the next read starts.
    pub end: u64,
    /// Identifies this log file; it changes when cdal.dll starts a new log (the game restarted).
    pub head: u64,
    /// The log was replaced since the last read: the caller should drop what it showed.
    pub restarted: bool,
    /// Bytes of older lines skipped because the log was long.
    pub skipped: u64,
}

/// The file's identity: its first line (CDAL writes the start time there) and, where the system keeps one,
/// its creation time. Same identity and a longer file means the same log grew.
/// None while the first line isn't complete (cdal.dll is still writing a new log).
fn identity(f: &mut std::fs::File, meta: &std::fs::Metadata) -> std::io::Result<Option<u64>> {
    let mut first = [0u8; 256];
    f.seek(SeekFrom::Start(0))?;
    let n = f.read(&mut first)?;
    let Some(nl) = first[..n].iter().position(|&b| b == b'\n') else {
        // No line break: an empty or half-written log, unless the first line is simply very long.
        return Ok((n == first.len()).then(|| fnv(&first, meta)));
    };
    Ok(Some(fnv(&first[..nl], meta)))
}

fn fnv(line: &[u8], meta: &std::fs::Metadata) -> u64 {
    // FNV-1a: stable across runs, unlike the std hasher.
    let mut h: u64 = 0xcbf29ce484222325;
    for &b in line {
        h = (h ^ b as u64).wrapping_mul(0x100000001b3);
    }
    if let Some(c) = meta.created().ok().and_then(|t| t.duration_since(std::time::UNIX_EPOCH).ok()) {
        h ^= c.as_nanos() as u64;
    }
    // The window gets this back as a JavaScript number, which holds 53 bits exactly; 0 means "no read yet".
    (h & ((1 << 53) - 1)).max(1)
}

/// Reads the log from byte `from`, given the `head` the last read returned (0 the first time).
/// A new log (other identity, or shorter than `from`) is read from its start; a first read of a long log
/// starts at a line boundary [`FIRST_READ_MAX`] bytes from its end. Only whole lines are returned.
pub fn read_from(path: &Path, from: u64, head: u64) -> std::io::Result<Chunk> {
    let mut f = std::fs::File::open(path)?;
    let meta = f.metadata()?;
    let len = meta.len();
    let Some(id) = identity(&mut f, &meta)? else {
        // A new log that's still empty: say it started over once, and read it properly next time.
        return Ok(Chunk {
            entries: vec![],
            end: 0,
            head: 0,
            restarted: head != 0,
            skipped: 0,
        });
    };
    let restarted = head != 0 && (id != head || from > len);
    let mut start = if restarted || head == 0 { 0 } else { from };
    let mut skipped = 0;
    if start == 0 && len > FIRST_READ_MAX {
        start = len - FIRST_READ_MAX;
        skipped = start;
    }
    f.seek(SeekFrom::Start(start))?;
    let mut buf = Vec::new();
    f.take((len - start).min(READ_MAX)).read_to_end(&mut buf)?;
    let mut begin = 0;
    if skipped > 0 {
        // Start after the first line break, so no half line is shown.
        begin = buf.iter().position(|&b| b == b'\n').map(|i| i + 1).unwrap_or(buf.len());
        skipped += begin as u64;
    }
    let end = buf
        .iter()
        .rposition(|&b| b == b'\n')
        .map(|i| i + 1)
        .unwrap_or(begin)
        .max(begin);
    let text = String::from_utf8_lossy(&buf[begin..end]);
    Ok(Chunk {
        entries: parse(&text),
        end: start + end as u64,
        head: id,
        restarted,
        skipped,
    })
}

#[derive(Debug, Clone, Default, Serialize)]
pub struct Summary {
    pub hooks: usize,
    pub patches: usize,
    pub refused: usize,
    pub foreign: usize,
    pub owners: Vec<String>,
}

pub fn summarize(entries: &[Entry]) -> Summary {
    let mut s = Summary::default();
    for e in entries {
        match e.kind {
            Kind::Hook => s.hooks += 1,
            Kind::Patch => s.patches += 1,
            Kind::Refused => s.refused += 1,
            Kind::Foreign => s.foreign += 1,
            _ => {}
        }
        if let Some(o) = &e.owner {
            if !s.owners.contains(o) {
                s.owners.push(o.clone());
            }
        }
    }
    s
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_group_line_names_its_mod() {
        let line = |t: &str| parse_line(&format!("2026-11-01 12:00:01  {t}")).unwrap();
        let e = line("group \"No damage for me\" for My Mod: installed (3 hooks and patches), on");
        assert_eq!((e.kind, e.owner.as_deref()), (Kind::Other, Some("My Mod")));
        let e = line("refused group \"Half damage\" for My Mod: X::Y: overlaps a patch at exe+0x1A2B3C0 by Other (item 2 of 3; none installed)");
        assert_eq!((e.kind, e.owner.as_deref()), (Kind::Refused, Some("My Mod")));
        assert!(e.advice.unwrap().contains("together or not at all"));
        let e = line("hook function exe+0x10 (X::Y) owner=My Mod priority=0 group=\"Half damage\"; chain: My Mod(0)");
        assert_eq!((e.owner.as_deref(), e.chain), (Some("My Mod"), vec!["My Mod".to_string()]));
    }

    #[test]
    fn parses_hook_lines() {
        let e = parse_line("2026-11-01 12:00:01  hook function exe+0x1A2B3C0 (StatusComponent::ApplyStatDelta) owner=My Mod priority=0; chain: Other(5) > My Mod(0)").unwrap();
        assert_eq!(e.kind, Kind::Hook);
        assert_eq!(e.owner.as_deref(), Some("My Mod"));
        assert_eq!(e.at.as_deref(), Some("exe+0x1A2B3C0"));
        assert_eq!(e.chain, vec!["Other", "My Mod"]);
        let r = parse_line("2026-11-01 12:00:02  refused function hook on id 10 for My Mod: id 10 has no value").unwrap();
        assert_eq!(r.kind, Kind::Refused);
        assert_eq!(r.owner.as_deref(), Some("My Mod"));
        assert_eq!(r.id, Some(10));
        assert!(r.advice.as_deref().unwrap().contains("no address on this game build"));
        let c = parse_line("2026-11-01 12:00:04  refused patch at exe+0x17AE086 for Mod B: overlaps the function hook at exe+0x17AE080 (owner Mod A)").unwrap();
        assert!(c.advice.as_deref().unwrap().starts_with("Conflict with Mod A"));
        let f =
            parse_line("2026-11-01 12:00:03  note: exe+0x10 was already hooked outside CDAL by Foo.asi; chaining on top of it")
                .unwrap();
        assert_eq!(f.kind, Kind::Foreign);
        assert_eq!(f.owner.as_deref(), Some("Foo.asi"));
        assert!(parse_line("garbage").is_none());
    }

    #[test]
    fn follows_a_growing_log_and_notices_a_new_one() {
        let p = std::env::temp_dir().join(format!("studio-hooks-{}.log", std::process::id()));
        let line = |n: u32| format!("2026-11-01 12:00:{n:02}  hook function exe+0x10 (X::Y) owner=M priority=0; chain: M(0)\n");
        std::fs::write(&p, format!("{}{}", line(1), line(2))).unwrap();
        let a = read_from(&p, 0, 0).unwrap();
        assert_eq!((a.entries.len(), a.restarted), (2, false));
        // Grows, with half a line at the end: only the whole line is read.
        std::fs::write(&p, format!("{}{}{}2026-11-01", line(1), line(2), line(3))).unwrap();
        let b = read_from(&p, a.end, a.head).unwrap();
        assert_eq!((b.entries.len(), b.restarted), (1, false));
        assert_eq!(b.entries[0].time, "2026-11-01 12:00:03");
        // A new log (another first line), even a longer one, is read from the start.
        // Unchanged, read again: nothing new and no restart (the identity survives a trip through JavaScript).
        let same = read_from(&p, b.end, b.head).unwrap();
        assert!(!same.restarted && same.entries.is_empty() && b.head < (1 << 53));
        std::fs::write(&p, format!("{}{}{}{}", line(9), line(10), line(11), line(12))).unwrap();
        let c = read_from(&p, b.end, b.head).unwrap();
        assert!(c.restarted);
        assert_eq!(c.entries.len(), 4);
        // Emptied, then written: one restart, then the new lines with no second restart.
        std::fs::write(&p, "").unwrap();
        let d = read_from(&p, c.end, c.head).unwrap();
        assert!(d.restarted && d.head == 0);
        std::fs::write(&p, line(20)).unwrap();
        let e = read_from(&p, d.end, d.head).unwrap();
        assert!(!e.restarted && e.entries.len() == 1);
        std::fs::remove_file(&p).ok();
    }

    #[test]
    fn a_long_log_starts_near_its_end_on_a_line_boundary() {
        let p = std::env::temp_dir().join(format!("studio-hooks-long-{}.log", std::process::id()));
        let one = "2026-11-01 12:00:01  hook function exe+0x10 (X::Y) owner=M priority=0; chain: M(0)\n";
        let n = (FIRST_READ_MAX as usize / one.len()) + 100;
        std::fs::write(&p, one.repeat(n)).unwrap();
        let a = read_from(&p, 0, 0).unwrap();
        assert!(a.skipped > 0);
        assert!(a.entries.len() < n && a.entries.len() > n / 2);
        assert!(a.entries.iter().all(|e| e.kind == Kind::Hook));
        assert_eq!(a.end, std::fs::metadata(&p).unwrap().len());
        std::fs::remove_file(&p).ok();
    }

    #[test]
    fn never_panics_on_junk() {
        let mut x: u64 = 0x9E3779B97F4A7C15;
        for _ in 0..2000 {
            let mut s = String::new();
            for _ in 0..(x % 200) {
                x ^= x << 13;
                x ^= x >> 7;
                x ^= x << 17;
                s.push(char::from_u32((x % 0x3000) as u32).unwrap_or('?'));
                if x % 7 == 0 {
                    s.push_str(
                        [
                            "  ",
                            "; chain: ",
                            " owner=",
                            " priority=",
                            "refused ",
                            " for ",
                            ": ",
                            "(",
                            " > ",
                        ][(x % 9) as usize],
                    );
                }
            }
            let _ = parse_line(&format!("2026-11-01 12:00:01  {s}"));
            let _ = parse_line(&s);
        }
    }
}
