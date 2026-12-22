//! The settings a BSX plugin (.dll) describes with `BSX_PLUGIN_SETTINGS`: reads them out of the file without
//! loading it, checks values and changes the plugin's INI file.
//!
//! The rules are those of bsx/src/plugin_settings.hpp and bsx/src/ini_edit.hpp; all of them run the cases in
//! bsx/tests/plugin_settings.json.

use std::fs;
use std::path::Path;

use serde::Serialize;
use serde_json::Value;

use crate::{doctor, pe, Error, Result};

const MAX_BYTES: usize = 65536;
const MAX_ITEMS: usize = 120;
const MAX_LABEL: usize = 127;
const MAX_NAME: usize = 63;
const MAX_VALUE: usize = 191;
const MAX_CHOICES: usize = 254;
const TYPES: [&str; 9] =
    ["section", "separator", "text", "checkbox", "slider", "combo", "hotkey", "input_text", "color"];

#[derive(Debug, Clone, Default, PartialEq, Serialize)]
pub struct Item {
    pub kind: String,
    pub label: String,
    pub section: String,
    pub key: String,
    pub default: String,
    pub min: f64,
    pub max: f64,
    pub step: f64,
    pub choices: Vec<String>,
    /// What the INI file says, or the default when it says nothing or something that doesn't fit.
    pub value: String,
}

#[derive(Debug, Clone, Default, PartialEq, Serialize)]
pub struct Page {
    /// The DLL's file name in BSX/plugins.
    pub file: String,
    pub title: String,
    pub items: Vec<Item>,
    /// Why the page can't be edited, or empty.
    pub error: String,
}

impl Item {
    fn stored(&self) -> bool {
        !matches!(self.kind.as_str(), "section" | "separator" | "text")
    }

    /// The value as it goes into the INI file, or None when it doesn't fit.
    pub fn check(&self, raw: &str) -> Option<String> {
        let text = trim(raw);
        if text.len() > MAX_VALUE || !plain(text) {
            return None;
        }
        match self.kind.as_str() {
            "checkbox" => match text.to_ascii_lowercase().as_str() {
                "1" | "true" | "on" | "yes" => Some("1".into()),
                "0" | "false" | "off" | "no" => Some("0".into()),
                _ => None,
            },
            "slider" => {
                let mut n = number(text).filter(|n| (self.min..=self.max).contains(n))?;
                if self.step > 0.0 && n != self.max {
                    n = (self.min + ((n - self.min) / self.step).round() * self.step).min(self.max);
                }
                Some(number_text(n))
            }
            "combo" => {
                let n: usize = text.parse().ok()?;
                (1..=self.choices.len()).contains(&n).then(|| n.to_string())
            }
            "hotkey" => (text.is_empty() || is_hotkey(text)).then(|| text.to_string()),
            "color" => {
                let hex = text.strip_prefix('#').filter(|h| h.len() == 6 || h.len() == 8)?;
                hex.bytes().all(|c| c.is_ascii_hexdigit()).then(|| {
                    format!("#{}{}", hex.to_ascii_uppercase(), if hex.len() == 6 { "FF" } else { "" })
                })
            }
            "input_text" => Some(text.to_string()),
            _ => None,
        }
    }

    pub fn expected(&self) -> String {
        match self.kind.as_str() {
            "checkbox" => "1 or 0".into(),
            "slider" => format!("a number {}..{}", number_text(self.min), number_text(self.max)),
            "combo" => format!("a number 1..{}", self.choices.len()),
            "hotkey" => "a key such as F8 or Ctrl+Shift+T, or nothing for none".into(),
            "color" => "a color such as #FF8800FF".into(),
            _ => format!("text of at most {MAX_VALUE} bytes on one line"),
        }
    }
}

fn trim(s: &str) -> &str {
    s.trim_matches([' ', '\t', '\r', '\n'])
}
fn plain(s: &str) -> bool {
    s.bytes().all(|c| c >= 32 && c != 127)
}
fn number_text(n: f64) -> String {
    let s = format!("{n:.6}");
    match s.trim_end_matches('0').trim_end_matches('.') {
        "-0" => "0".into(),
        s => s.into(),
    }
}
fn number(s: &str) -> Option<f64> {
    if s.len() > 32 || !s.bytes().all(|c| c.is_ascii_digit() || c == b'.' || c == b'-') {
        return None;
    }
    s.parse().ok().filter(|n: &f64| n.is_finite())
}

/// The chords bsx/lua/hotkey.hpp reads.
fn is_hotkey(text: &str) -> bool {
    const NAMES: &str = " backspace tab enter return ret pause capslock escape esc space pageup pgup pagedown pgdn end home \
        left up right down printscreen insert ins delete del num0 num1 num2 num3 num4 num5 num6 num7 num8 num9 multiply \
        add subtract decimal divide numlock scrolllock mouse3 middle mmb mbutton mouse4 xbutton1 mb4 mouse5 xbutton2 mb5 \
        semicolon equal equals comma minus hyphen period dot slash grave tilde backtick lbracket leftbracket backslash \
        rbracket rightbracket apostrophe quote oem102 pad_a pad_b pad_x pad_y pad_rb pad_lb pad_lt pad_rt pad_up pad_down \
        pad_left pad_right pad_menu pad_view pad_ls pad_rs pad_lstick_up pad_lstick_down pad_lstick_right pad_lstick_left \
        pad_rstick_up pad_rstick_down pad_rstick_right pad_rstick_left ";
    if text.len() > 64 || !text.is_ascii() {
        return false;
    }
    let text = text.to_ascii_lowercase();
    let mut tokens: Vec<&str> = text.split('+').map(|t| t.trim_matches([' ', '\t'])).collect();
    let key = tokens.pop().unwrap_or("");
    let mut seen: Vec<&str> = Vec::new();
    for t in tokens {
        let t = if t == "control" { "ctrl" } else { t };
        if !["ctrl", "alt", "shift", "win"].contains(&t) || seen.contains(&t) {
            return false;
        }
        seen.push(t);
    }
    let digits = |s: &str| s.bytes().all(|c| c.is_ascii_digit());
    let known = match key.len() {
        0 => false,
        1 => key.as_bytes()[0].is_ascii_alphanumeric(),
        2 | 3 if key.starts_with('f') && !key.starts_with("f0") && digits(&key[1..]) => {
            key[1..].parse::<u32>().is_ok_and(|n| n <= 24)
        }
        7 if key.starts_with("numpad") => digits(&key[6..]),
        _ => !key.contains(' ') && NAMES.contains(&format!(" {key} ")),
    };
    known && (seen.is_empty() || !key.starts_with("pad_"))
}

/// Reads a description. The error says which item and why. An item type this version doesn't know is left out.
pub fn parse(text: &str) -> Result<Page> {
    let err = |s: &str| Err(Error::new(s));
    if text.len() > MAX_BYTES {
        return err("longer than 65536 bytes");
    }
    let root: Value = serde_json::from_str(text).map_err(|e| Error::new(e.to_string()))?;
    if !root.is_object() {
        return err("not a JSON object");
    }
    // None: there, but no text that fits. Some(None): left out.
    let field = |from: &Value, name: &str, limit: usize| -> Option<Option<String>> {
        match from.get(name) {
            None => Some(None),
            Some(Value::String(s)) if s.len() <= limit && plain(s) => Some(Some(s.clone())),
            Some(_) => None,
        }
    };
    let section_ok = |s: &String| !s.is_empty() && s == trim(s) && !s.contains(['[', ']']);
    let mut page = Page::default();
    match field(&root, "title", MAX_LABEL) {
        Some(t) => page.title = t.unwrap_or_default(),
        None => return err("\"title\" must be text of at most 127 bytes"),
    }
    let section = match field(&root, "section", MAX_NAME).map(|s| s.unwrap_or_else(|| "Main".into())) {
        Some(s) if section_ok(&s) => s,
        _ => return err("\"section\" must be an INI section name of 1 to 63 bytes"),
    };
    let rows = match root.get("items").and_then(Value::as_array) {
        Some(a) if (1..=MAX_ITEMS).contains(&a.len()) => a,
        _ => return err("\"items\" must be a list of 1 to 120 items"),
    };
    for (i, row) in rows.iter().enumerate() {
        let fail = |why: &str| Err(Error::new(format!("item {}: {why}", i + 1)));
        let Some(kind) = row.get("type").and_then(Value::as_str) else {
            return fail("needs a \"type\"");
        };
        if !TYPES.contains(&kind) {
            continue;
        }
        let mut item = Item { kind: kind.into(), section: section.clone(), max: 10.0, ..Default::default() };
        match field(row, "label", MAX_LABEL) {
            Some(l) => item.label = l.unwrap_or_default(),
            None => return fail("\"label\" must be text of at most 127 bytes"),
        }
        if !item.stored() {
            if kind != "separator" && item.label.is_empty() {
                return fail("needs a \"label\"");
            }
            page.items.push(item);
            continue;
        }
        match field(row, "key", MAX_NAME).flatten() {
            Some(k) if !k.is_empty() && k == trim(&k) && !k.contains('=') && !k.starts_with([';', '#', '[']) => item.key = k,
            _ => return fail("\"key\" must be an INI key of 1 to 63 bytes"),
        }
        match field(row, "section", MAX_NAME).map(|s| s.unwrap_or_else(|| section.clone())) {
            Some(s) if section_ok(&s) => item.section = s,
            _ => return fail("\"section\" must be an INI section name of 1 to 63 bytes"),
        }
        if page.items.iter().any(|o| o.stored() && o.section == item.section && o.key == item.key) {
            return fail(&format!("[{}] {} is already described", item.section, item.key));
        }
        if item.label.is_empty() {
            item.label = item.key.clone();
        }
        if kind == "slider" {
            let mut ok = true;
            for (name, out) in [("min", &mut item.min), ("max", &mut item.max), ("step", &mut item.step)] {
                match row.get(name).map(Value::as_f64) {
                    None => {}
                    Some(Some(n)) if n.abs() <= 1e9 => *out = n,
                    Some(_) => ok = false,
                }
            }
            let step = item.step;
            if !ok || item.min >= item.max || step < 0.0 || step > item.max - item.min || (step > 0.0 && step < 1e-6) {
                return fail("\"min\", \"max\" and \"step\" must be numbers with min below max");
            }
        }
        if kind == "combo" {
            let list = row.get("items").and_then(Value::as_array).map(Vec::as_slice).unwrap_or_default();
            item.choices = list.iter().filter_map(Value::as_str).filter(|s| !s.is_empty() && plain(s)).map(String::from).collect();
            let bytes: usize = item.choices.iter().map(|s| s.len() + 1).sum();
            if item.choices.is_empty() || item.choices.len() != list.len() || bytes > MAX_CHOICES {
                return fail("\"items\" must be a list of texts, together at most 254 bytes");
            }
        }
        let default = match (row.get("default"), kind) {
            (None, "checkbox") => Some("0".into()),
            (None, "slider") => Some(number_text(item.min)),
            (None, "combo") => Some("1".into()),
            (None, "color") => Some("#FFFFFFFF".into()),
            (None, _) => Some(String::new()),
            (Some(Value::Bool(b)), "checkbox") => Some(u8::from(*b).to_string()),
            (Some(Value::Number(n)), "slider" | "combo") => n.as_f64().map(number_text),
            (Some(Value::String(s)), "hotkey" | "input_text" | "color") => Some(s.clone()),
            _ => None,
        };
        match default.and_then(|d| item.check(&d)) {
            Some(d) => item.default = d,
            None => return fail(&format!("\"default\" must be {}", item.expected())),
        }
        item.value = item.default.clone();
        page.items.push(item);
    }
    Ok(page)
}

/// Every key=value of an INI file, as BSX reads a plugin's: names are case-sensitive and the last one counts.
fn read_values(text: &str) -> Vec<(String, String, String)> {
    let mut out: Vec<(String, String, String)> = Vec::new();
    let mut section = "";
    for line in text.strip_prefix('\u{feff}').unwrap_or(text).split('\n').map(trim) {
        if line.is_empty() || line.starts_with([';', '#']) {
            continue;
        }
        if let Some(rest) = line.strip_prefix('[') {
            section = trim(rest.strip_suffix(']').unwrap_or("<invalid>"));
        } else if let Some((k, v)) = line.split_once('=') {
            out.push((section.into(), trim(k).into(), trim(v).into()));
        }
    }
    out
}

/// Changes one value and keeps every other line, as bsx/src/ini_edit.hpp does.
fn update_ini(text: &str, section: &str, key: &str, value: &str) -> String {
    let (bom, body) = match text.strip_prefix('\u{feff}') {
        Some(rest) => ("\u{feff}", rest),
        None => ("", text),
    };
    let nl = if body.contains("\r\n") { "\r\n" } else { "\n" };
    let mut lines: Vec<String> = body.split('\n').map(|l| l.strip_suffix('\r').unwrap_or(l).to_string()).collect();
    if lines.last().is_some_and(String::is_empty) {
        lines.pop();
    }
    let (mut current, mut found, mut end) = (String::new(), None, None);
    let mut seen = section.is_empty();
    for (i, line) in lines.iter().enumerate() {
        let t = trim(line);
        if t.is_empty() || t.starts_with([';', '#']) {
            if current == section && !section.is_empty() {
                end = Some(i + 1);
            }
        } else if let Some(name) = t.strip_prefix('[').and_then(|r| r.strip_suffix(']')) {
            current = trim(name).to_string();
            if current == section {
                seen = true;
                end = Some(i + 1);
            }
        } else if let Some((k, _)) = t.split_once('=') {
            if current == section {
                end = Some(i + 1);
                if trim(k) == key {
                    found = Some(i);
                }
            }
        }
    }
    let entry = format!("{key}={value}");
    if let Some(i) = found {
        lines[i] = entry;
    } else if seen {
        lines.insert(end.unwrap_or(0), entry);
    } else {
        if lines.last().is_some_and(|l| !l.is_empty()) {
            lines.push(String::new());
        }
        lines.push(format!("[{section}]"));
        lines.push(entry);
    }
    let mut out = String::from(bom);
    for l in &lines {
        out.push_str(l);
        out.push_str(nl);
    }
    out
}

fn read_ini(path: &Path) -> Result<String> {
    if !path.exists() {
        return Ok(String::new());
    }
    let bytes = fs::read(path)?;
    let name = path.file_name().unwrap_or_default().to_string_lossy();
    if bytes.len() > MAX_BYTES {
        return Err(Error::new(format!("{name} is larger than 65536 bytes")));
    }
    String::from_utf8(bytes).map_err(|_| Error::new(format!("{name} is not UTF-8; save it as UTF-8 first")))
}

fn page_of(dll: &Path) -> Option<Page> {
    if fs::metadata(dll).ok()?.len() > 64 << 20 {
        return None;
    }
    let text = pe::exported_text_bytes(&fs::read(dll).ok()?, "bsx_plugin_settings", MAX_BYTES)?;
    let file = dll.file_name()?.to_string_lossy().into_owned();
    let mut page = match String::from_utf8(text).map_err(|e| Error::new(e.to_string())).and_then(|t| parse(&t)) {
        Ok(p) => p,
        Err(e) => return Some(Page { title: file.clone(), file, error: e.to_string(), ..Default::default() }),
    };
    if page.title.is_empty() {
        page.title = file.rsplit_once('.').map_or(file.as_str(), |(stem, _)| stem).to_string();
    }
    match read_ini(&dll.with_file_name(format!("{file}.ini"))) {
        Ok(ini) => {
            let values = read_values(&ini);
            for item in page.items.iter_mut().filter(|i| i.stored()) {
                let found = values.iter().rev().find(|(s, k, _)| *s == item.section && *k == item.key);
                if let Some(v) = found.and_then(|(_, _, v)| item.check(v)) {
                    item.value = v;
                }
            }
        }
        Err(e) => page.error = e.to_string(),
    }
    page.file = file;
    Some(page)
}

/// The settings pages of the plugins in BSX/plugins, by title. Plugins without a description aren't listed.
pub fn list(bin64: &Path) -> Vec<Page> {
    let plugins = doctor::normalize_game_path(bin64).join("BSX").join("plugins");
    let mut out: Vec<Page> = fs::read_dir(plugins)
        .into_iter()
        .flatten()
        .flatten()
        .map(|e| e.path())
        .filter(|p| p.extension().is_some_and(|e| e.eq_ignore_ascii_case("dll")))
        .filter_map(|p| page_of(&p))
        .collect();
    out.sort_by_key(|p| p.title.to_lowercase());
    out
}

/// Saves changed values, each (section, key, value), to one plugin's INI file and returns its page.
pub fn save(bin64: &Path, file: &str, changes: &[(String, String, String)]) -> Result<Page> {
    let page = list(bin64)
        .into_iter()
        .find(|p| p.file == file)
        .ok_or_else(|| Error::new(format!("{file} has no settings in BSX/plugins")))?;
    if !page.error.is_empty() {
        return Err(Error::new(page.error));
    }
    let dll = doctor::normalize_game_path(bin64).join("BSX").join("plugins").join(file);
    let path = dll.with_file_name(format!("{file}.ini"));
    let mut text = read_ini(&path)?;
    for (section, key, value) in changes {
        let item = page
            .items
            .iter()
            .find(|i| i.stored() && i.section == *section && i.key == *key)
            .ok_or_else(|| Error::new(format!("{file} has no setting [{section}] {key}")))?;
        let value = item
            .check(value)
            .ok_or_else(|| Error::new(format!("{}: expected {}", item.label, item.expected())))?;
        text = update_ini(&text, section, key, &value);
    }
    if text.len() > MAX_BYTES {
        return Err(Error::new(format!("{file}.ini would be larger than 65536 bytes")));
    }
    if !changes.is_empty() {
        let tmp = path.with_extension("ini.tmp");
        fs::write(&tmp, &text)?;
        fs::rename(&tmp, &path)?;
    }
    page_of(&dll).ok_or_else(|| Error::new(format!("{file} has no settings")))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn cases() -> Value {
        serde_json::from_str(include_str!("../../../bsx/tests/plugin_settings.json")).unwrap()
    }
    fn text<'a>(v: &'a Value, name: &str) -> &'a str {
        v[name].as_str().unwrap()
    }

    #[test]
    fn shared_descriptions() {
        let all = cases();
        for c in all["descriptions"].as_array().unwrap() {
            let got = parse(text(c, "text"));
            let name = text(c, "name");
            match c["items"].as_array() {
                None => assert!(got.is_err(), "{name}"),
                Some(want) => {
                    let got: Vec<Value> = got
                        .unwrap_or_else(|e| panic!("{name}: {e}"))
                        .items
                        .iter()
                        .map(|i| serde_json::json!({"type": i.kind, "section": i.section, "key": i.key, "default": i.default}))
                        .collect();
                    assert_eq!(&got, want, "{name}");
                }
            }
        }
    }

    #[test]
    fn shared_values_and_edits() {
        let all = cases();
        for c in all["values"].as_array().unwrap() {
            let page = parse(&serde_json::json!({"items": [c["item"]]}).to_string()).unwrap();
            assert_eq!(page.items[0].check(text(c, "value")).as_deref(), c["expect"].as_str(), "{c}");
        }
        for c in all["edits"].as_array().unwrap() {
            let got = update_ini(text(c, "before"), text(c, "section"), text(c, "key"), text(c, "value"));
            assert_eq!(got, text(c, "after"), "{c}");
        }
    }

    #[test]
    fn every_hotkey_name_of_the_host() {
        let host = include_str!("../../../bsx/lua/hotkey.hpp");
        let names = host.split("names[] = {").nth(1).unwrap().split("for (const auto").next().unwrap();
        let names: Vec<&str> = names.split("{\"").skip(1).map(|s| s.split('"').next().unwrap()).collect();
        assert!(names.len() > 90);
        for n in names {
            assert!(is_hotkey(n), "{n}");
        }
        for bad in ["", "ctrl", "ctrl+ctrl+a", "a+b", "f0", "f25", "numpadx", "left up", "é"] {
            assert!(!is_hotkey(bad), "{bad}");
        }
    }

    #[test]
    fn last_value_counts() {
        let v = read_values("\u{feff}k=0\r\n[A]\r\n; k=9\r\nk = 1 ; note\r\nk=2\r\n[a]\nk=3");
        let get = |s: &str| v.iter().rev().find(|x| x.0 == s && x.1 == "k").map(|x| x.2.as_str());
        assert_eq!((get(""), get("A"), get("a"), get("B")), (Some("0"), Some("2"), Some("3"), None));
    }

    /// A 64-bit DLL with one export, `bsx_plugin_settings`.
    fn dll(settings: &str) -> Vec<u8> {
        let mut b = vec![0u8; 0x300];
        let mut put = |at: usize, bytes: &[u8]| b[at..at + bytes.len()].copy_from_slice(bytes);
        put(0, b"MZ");
        put(0x3C, &0x80u32.to_le_bytes());
        put(0x80, b"PE\0\0");
        put(0x86, &1u16.to_le_bytes());
        put(0x94, &240u16.to_le_bytes());
        put(0x98, &0x20Bu16.to_le_bytes());
        put(0x98 + 112, &0x200u32.to_le_bytes());
        let size = (0x100 + settings.len() as u32 + 1).to_le_bytes();
        for (at, v) in [(8, size), (12, 0x200u32.to_le_bytes()), (16, size), (20, 0x200u32.to_le_bytes())] {
            put(0x98 + 240 + at, &v);
        }
        for (at, v) in [(24, 1u32), (28, 0x230), (32, 0x234), (36, 0x238)] {
            put(0x200 + at, &v.to_le_bytes());
        }
        put(0x230, &0x300u32.to_le_bytes());
        put(0x234, &0x240u32.to_le_bytes());
        put(0x240, b"bsx_plugin_settings\0");
        b.extend_from_slice(settings.as_bytes());
        b.push(0);
        b
    }

    #[test]
    fn reads_and_saves_a_plugin() {
        let bin = std::env::temp_dir().join(format!("cdal-plugin-settings-{}", std::process::id()));
        let plugins = bin.join("BSX").join("plugins");
        fs::create_dir_all(&plugins).unwrap();
        fs::write(
            plugins.join("tally.dll"),
            dll(r#"{"title": "Tally", "items": [{"type": "slider", "key": "Lines", "min": 1, "max": 20, "step": 1, "default": 5}, {"type": "checkbox", "key": "On"}]}"#),
        )
        .unwrap();
        fs::write(plugins.join("wrong.dll"), dll("{}")).unwrap();
        fs::write(plugins.join("plain.dll"), b"MZ").unwrap();
        fs::write(plugins.join("tally.dll.ini"), "; mine\n[Main]\nLines=99\nOn=1\n").unwrap();

        let pages = list(&bin);
        assert_eq!(pages.iter().map(|p| p.file.as_str()).collect::<Vec<_>>(), ["tally.dll", "wrong.dll"]);
        assert_eq!((pages[0].items[0].value.as_str(), pages[0].items[1].value.as_str()), ("5", "1"));
        assert!(pages[1].error.contains("\"items\""));

        let change = |k: &str, v: &str| save(&bin, "tally.dll", &[("Main".into(), k.into(), v.into())]);
        assert_eq!(change("Lines", "12").unwrap().items[0].value, "12");
        assert_eq!(fs::read_to_string(plugins.join("tally.dll.ini")).unwrap(), "; mine\n[Main]\nLines=12\nOn=1\n");
        assert!(change("Lines", "21").unwrap_err().to_string().contains("a number 1..20"));
        assert!(change("Other", "1").is_err());
        assert!(save(&bin, "..\\tally.dll", &[]).is_err());
        fs::write(plugins.join("tally.dll.ini"), b"\xFF\xFE[\0").unwrap();
        assert!(change("Lines", "3").is_err());
        assert_eq!(fs::read(plugins.join("tally.dll.ini")).unwrap(), b"\xFF\xFE[\0");
        fs::remove_dir_all(&bin).unwrap();
    }
}
