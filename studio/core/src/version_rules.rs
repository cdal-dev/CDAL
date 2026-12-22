// SPDX-License-Identifier: LicenseRef-CDAL-BSX-Source-Available-1.0
//! Version rules in script.json: "Name", "Name >=1.2", "Name <2" or "Name >=1.2 <2". The same syntax as
//! `bsx/src/version_rule.hpp` and `cdal_tools/version_rules.py`; all three run `bsx/tests/version_rules.tsv`.

pub const SYNTAX: &str = "expected Name, Name >=1.2, Name <2 or Name >=1.2 <2";

type Numbers = [u32; 4];

#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct Rule {
    pub name: String,
    min: Option<Numbers>,
    below: Option<Numbers>,
}

const BLANK: [char; 2] = [' ', '\t'];

/// The leading numbers of a version and what follows them; None when it doesn't start with a number.
fn numbers(version: &str) -> Option<(Numbers, &str)> {
    let v = version.trim_matches(BLANK);
    let mut rest = v.strip_prefix(['v', 'V']).unwrap_or(v);
    let mut out = Numbers::default();
    for (i, slot) in out.iter_mut().enumerate() {
        let part = if i == 0 { Some(rest) } else { rest.strip_prefix('.') };
        let digits = part.map_or(0, |p| p.bytes().take_while(u8::is_ascii_digit).count());
        let Some(part) = part.filter(|_| digits > 0) else {
            if i == 0 {
                return None;
            }
            break;
        };
        *slot = part[..digits].parse().ok()?;
        rest = &part[digits..];
    }
    Some((out, rest))
}

/// None when the rule can't be read.
pub fn parse(text: &str) -> Option<Rule> {
    let at = text.find(['<', '>']).unwrap_or(text.len());
    let mut rule = Rule { name: text[..at].trim_matches(BLANK).to_string(), ..Rule::default() };
    let mut rest = &text[at..];
    while !rest.is_empty() {
        let (slot, after) = match rest.strip_prefix(">=") {
            Some(after) => (&mut rule.min, after),
            None => (&mut rule.below, rest.strip_prefix('<')?),
        };
        let end = after.find(['<', '>']).unwrap_or(after.len());
        let (version, "") = numbers(&after[..end])? else { return None };
        if slot.replace(version).is_some() {
            return None;
        }
        rest = &after[end..];
    }
    let empty = matches!((rule.min, rule.below), (Some(min), Some(below)) if min >= below);
    (!rule.name.is_empty() && !empty).then_some(rule)
}

impl Rule {
    pub fn ranged(&self) -> bool {
        self.min.is_some() || self.below.is_some()
    }

    /// Whether the installed version is in the range; None when it isn't a number.
    pub fn matches(&self, installed: &str) -> Option<bool> {
        if !self.ranged() {
            return Some(true);
        }
        let (have, _) = numbers(installed)?;
        Some(self.min.is_none_or(|v| have >= v) && self.below.is_none_or(|v| have < v))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn shared_cases() {
        let cases = include_str!("../../../bsx/tests/version_rules.tsv");
        let mut count = 0;
        for line in cases.lines().filter(|l| !l.is_empty() && !l.starts_with('#')) {
            let [rule, installed, want] = line.split('\t').collect::<Vec<_>>()[..] else { panic!("{line:?}") };
            let got = match parse(rule).map(|r| r.matches(installed)) {
                None => "bad",
                Some(Some(true)) => "yes",
                Some(Some(false)) => "no",
                Some(None) => "unknown",
            };
            assert_eq!(got, want, "{line:?}");
            count += 1;
        }
        assert!(count > 25);
    }
}
