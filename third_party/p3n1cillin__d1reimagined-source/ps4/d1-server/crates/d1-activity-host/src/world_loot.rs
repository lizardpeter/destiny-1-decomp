// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//! The chests and material nodes of the public areas (`D1_AH_PUBLIC_AMBIENT`).
//!
//! Content has each of them as one object row (kind 4) of the area's own chest or node bundle, with 5 to 64 places. The live
//! public instances listed these rows (`fixtures/56578/public`). The row says at which place it stands (`+4`, 56578 0x124af7).
//! The client opens it by itself and reports the opening with the place (`gather.rs`), which is how the host knows which it was.
//!
//! Where the places are is the game's data: `lab/script-runner/tools/lootplaces.py` reads it from the player's own copy, and
//! nothing of it is here. Without that export there are none, as before.

use std::collections::{BTreeMap, HashMap, HashSet};
use std::path::Path;
use std::time::{Duration, Instant};

use crate::gather::Opened;
use crate::row_encoders::KIND_OBJECT;
use crate::rows::{Row, RowKey};

/// How long an opened one stays for the others. OURS: players' accounts say "a short time".
pub const STAYS: Duration = Duration::from_secs(30);
/// How long after the first opening a chest is back, at another place. Players' accounts: about 90 s.
pub const CHEST_BACK: Duration = Duration::from_secs(90);
/// The same for a material node. OURS: players' accounts only say that it takes longer than a chest.
pub const NODE_BACK: Duration = Duration::from_secs(180);
/// How far a report's place may be from the content's, in the game's units.
const NEAR: f32 = 1.5;

#[derive(Debug, Clone, PartialEq)]
pub struct Site {
    pub kind: Opened,
    pub places: Vec<[f32; 3]>,
}

/// Every world's chests and nodes, by the world's name.
pub type Sites = HashMap<String, BTreeMap<RowKey, Site>>;

/// `<world>.places.json` in `dir` for each of `worlds` that has one.
pub fn load(dir: &Path, worlds: &[&str]) -> Result<Sites, String> {
    let mut out = Sites::new();
    for world in worlds {
        let path = dir.join(format!("{world}.places.json"));
        if path.is_file() {
            let text = std::fs::read_to_string(&path).map_err(|e| format!("{}: {e}", path.display()))?;
            out.insert(world.to_string(), parse(&text).map_err(|e| format!("{}: {e}", path.display()))?);
        }
    }
    Ok(out)
}

fn parse(text: &str) -> Result<BTreeMap<RowKey, Site>, String> {
    #[derive(serde::Deserialize)]
    struct Entry {
        kind: String,
        places: Vec<[f32; 3]>,
    }
    let bundles: BTreeMap<u32, BTreeMap<i16, Entry>> = serde_json::from_str(text).map_err(|e| e.to_string())?;
    let mut out = BTreeMap::new();
    for (group, rows) in bundles {
        for (index, e) in rows {
            let kind = match e.kind.as_str() {
                "chest" => Opened::Chest,
                "node" => Opened::Node,
                other => return Err(format!("{group:#010x}/{index} is a {other:?}")),
            };
            if !e.places.is_empty() {
                out.insert(RowKey { group, kind: KIND_OBJECT, index }, Site { kind, places: e.places });
            }
        }
    }
    Ok(out)
}

#[derive(Debug, Clone)]
struct Standing {
    site: Site,
    incarnation: u32,
    place: usize,
    up: bool,
    /// When somebody first opened it, and who has.
    opened: Option<Instant>,
    by: HashSet<[u8; 8]>,
}

/// What a report of an opening says about one of these.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Report {
    First(Opened),
    /// This player opened it before, since it is there.
    Again(Opened),
}

/// The chests and nodes of one public instance.
#[derive(Debug, Clone, Default)]
pub struct WorldLoot {
    all: BTreeMap<RowKey, Standing>,
    started: bool,
}

impl WorldLoot {
    /// Those of `sites` that the instance's list names.
    pub fn new(sites: &BTreeMap<RowKey, Site>, listed: impl Fn(&RowKey) -> bool) -> Self {
        let standing = |site: &Site| Standing { site: site.clone(), incarnation: 0, place: 0, up: false, opened: None, by: HashSet::new() };
        Self { all: sites.iter().filter(|(k, _)| listed(k)).map(|(k, s)| (*k, standing(s))).collect(), started: false }
    }

    pub fn len(&self) -> usize {
        self.all.len()
    }

    pub fn is_empty(&self) -> bool {
        self.all.is_empty()
    }

    /// The rows that change now. `pick(n)` is a number below `n`.
    pub fn tick(&mut self, now: Instant, mut pick: impl FnMut(usize) -> usize) -> Vec<(RowKey, Row)> {
        let mut out = Vec::new();
        for key in self.all.keys().copied().collect::<Vec<_>>() {
            let s = &self.all[&key];
            let since = s.opened.map(|t| now.saturating_duration_since(t));
            let back = if s.site.kind == Opened::Chest { CHEST_BACK } else { NODE_BACK };
            let appears = !self.started || (!s.up && since.is_some_and(|d| d >= back));
            if !appears && !(s.up && since.is_some_and(|d| d >= STAYS)) {
                continue;
            }
            let place = if appears { self.free_place(s, &mut pick) } else { s.place };
            let s = self.all.get_mut(&key).expect("one of its own keys");
            // One taken away is a new incarnation that is not there: how the original host does it.
            (s.incarnation, s.place, s.up) = (s.incarnation + 1, place, appears);
            if appears {
                s.opened = None;
                s.by.clear();
            }
            out.push((key, row(s)));
        }
        self.started = true;
        out
    }

    /// A place for `s` where no other one stands (some have places in common), and not the one it just had.
    fn free_place(&self, s: &Standing, pick: &mut impl FnMut(usize) -> usize) -> usize {
        let other = |i: &usize| s.incarnation == 0 || *i != s.place;
        let taken = |i: &usize| self.all.values().any(|o| o.up && apart(o.site.places[o.place], s.site.places[*i]) <= NEAR * NEAR);
        let all = 0..s.site.places.len();
        let mut free: Vec<usize> = all.clone().filter(|i| other(i) && !taken(i)).collect();
        if free.is_empty() {
            free = all.filter(other).collect();
        }
        if free.is_empty() { s.place } else { free[pick(free.len()) % free.len()] }
    }

    /// `player` reports to have opened something at `at`.
    pub fn opened(&mut self, at: [f32; 3], player: [u8; 8], now: Instant) -> Option<Report> {
        let far = |s: &Standing| apart(s.site.places[s.place], at);
        let s = self.all.values_mut().filter(|s| s.up).min_by(|a, b| far(a).total_cmp(&far(b)))?;
        if far(s) > NEAR * NEAR {
            tracing::info!("gathered: at {at:?} is none of this area's own: the nearest, a {:?}, is {:.1} away", s.site.kind, far(s).sqrt());
            return None;
        }
        s.opened.get_or_insert(now);
        Some(if s.by.insert(player) { Report::First(s.site.kind) } else { Report::Again(s.site.kind) })
    }
}

/// How far apart two places are, squared.
fn apart(a: [f32; 3], b: [f32; 3]) -> f32 {
    a.iter().zip(b).map(|(a, b)| (a - b) * (a - b)).sum()
}

fn row(s: &Standing) -> Row {
    Row { has_a: true, has_b: true, a: Some((crate::row_encoders::TAG_OBJECT, crate::row_encoders::object_at(s.incarnation, s.place as u32, s.up))), b: None }
}

#[cfg(test)]
mod tests {
    use super::*;

    const TEXT: &str = r#"{"17": {"0": {"kind": "chest", "places": [[1, 2, 3], [10, 20, 30], [40, 50, 60]]}, "2": {"kind": "node", "places": [[5, 5, 5], [100, 100, 5]]}}}"#;
    const CHEST: RowKey = RowKey { group: 17, kind: 4, index: 0 };
    const NODE: RowKey = RowKey { group: 17, kind: 4, index: 2 };

    /// (row, incarnation, place, there) of each row.
    fn says(rows: &[(RowKey, Row)]) -> Vec<(RowKey, u32, u32, bool)> {
        let at = |i: &[u8], o: usize| u32::from_le_bytes(i[o..o + 4].try_into().unwrap());
        rows.iter().map(|(k, r)| (*k, r.a.as_ref().unwrap())).map(|(k, (_, i))| (k, at(i, 0), at(i, 4), i[8] == 1)).collect()
    }

    #[test]
    fn a_chest_is_paid_once_a_player_stays_for_the_others_and_is_back_elsewhere() {
        let sites = parse(TEXT).unwrap();
        let mut w = WorldLoot::new(&sites, |_| true);
        let t0 = Instant::now();
        let at = |s: u64| t0 + Duration::from_secs(s);
        assert_eq!(says(&w.tick(t0, |_| 1)), [(CHEST, 1, 1, true), (NODE, 1, 1, true)]);
        assert!(w.tick(at(600), |_| 0).is_empty(), "an unopened one stays where it is");
        let (one, two) = ([1; 8], [2; 8]);
        assert_eq!(w.opened([1.0, 2.0, 3.0], one, at(600)), None, "it is not at that place");
        assert_eq!(w.opened([10.2, 20.0, 30.9], one, at(600)), Some(Report::First(Opened::Chest)));
        assert_eq!(w.opened([10.0, 20.0, 30.0], one, at(601)), Some(Report::Again(Opened::Chest)));
        assert_eq!(w.opened([10.0, 20.0, 30.0], two, at(620)), Some(Report::First(Opened::Chest)), "each player once");
        assert!(w.tick(at(629), |_| 0).is_empty());
        assert_eq!(says(&w.tick(at(630), |_| 0)), [(CHEST, 2, 1, false)], "gone, counted from the first opening");
        assert_eq!(w.opened([10.0, 20.0, 30.0], two, at(631)), None);
        assert!(w.tick(at(689), |_| 0).is_empty());
        for (pick, place) in [(0, 0), (1, 2)] {
            assert_eq!(says(&w.clone().tick(at(690), |_| pick)), [(CHEST, 3, place, true)], "never where it was");
        }
        w.tick(at(690), |_| 0);
        assert_eq!(w.opened([1.0, 2.0, 3.0], one, at(700)), Some(Report::First(Opened::Chest)), "a new one pays again");
        assert_eq!(w.opened([100.0, 100.0, 5.0], one, at(700)), Some(Report::First(Opened::Node)));
        w.tick(at(730), |_| 0);
        assert_eq!(says(&w.tick(at(790), |_| 0)), [(CHEST, 5, 1, true)]);
        assert!(w.tick(at(879), |_| 0).is_empty());
        assert_eq!(says(&w.tick(at(880), |_| 0)), [(NODE, 3, 0, true)], "a node takes longer");
    }

    #[test]
    fn two_with_the_same_places_never_stand_at_one() {
        let sites = parse(r#"{"17": {"0": {"kind": "node", "places": [[1, 1, 1], [9, 9, 9]]}, "1": {"kind": "node", "places": [[1, 1, 1], [9, 9, 9]]}, "2": {"kind": "node", "places": [[1, 1, 2]]}}}"#).unwrap();
        let rows = says(&WorldLoot::new(&sites, |_| true).tick(Instant::now(), |_| 0));
        assert_eq!(rows.iter().map(|r| r.2).collect::<Vec<_>>(), [0, 1, 0], "the last has no other");
    }

    #[test]
    fn only_listed_rows_are_there_and_a_file_that_is_wrong_is_refused() {
        let sites = parse(TEXT).unwrap();
        let mut w = WorldLoot::new(&sites, |k| *k == NODE);
        assert_eq!((w.len(), says(&w.tick(Instant::now(), |_| 0))), (1, vec![(NODE, 1, 0, true)]));
        assert!(parse(r#"{"17": {"0": {"kind": "door", "places": [[1, 2, 3]]}}}"#).is_err());
        assert!(parse("[]").is_err());
        assert!(load(Path::new("/no such folder"), &["ambient_cosmo"]).unwrap().is_empty(), "no export: none");
    }
}
