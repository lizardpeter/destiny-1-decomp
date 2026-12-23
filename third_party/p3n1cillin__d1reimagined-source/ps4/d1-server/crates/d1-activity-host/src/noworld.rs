// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later

//! A defined server-side path for every activity the client can launch whose client-table row names
//! no world (`ps4/fixtures/56578/worlds/activities.tsv`, world `-`).
//!
//! ⭐ Knob: `D1_AH_NOWORLD_RESOLVE=1` (`main.rs`, with `D1_AH_ACTIVITY_FOLLOW_FILE` +
//! `D1_AH_ACTIVITY_TABLE`). Unset or `0` = today's behaviour, byte for byte. Needs `D1_AH_WORLDS`
//! (the generated tables); `D1_AH_PLAYLISTS` names the playlist table (default
//! `ps4/fixtures/56578/activities/matchmaking-playlists.tsv`). Every world-less row logs one
//! `noworld:` line naming its class and what the host did. These are stubs, not content.
//!
//! Limits, chosen on purpose for an explicit opt-in: the hook sits in the activity-follow block, so
//! without `D1_AH_ACTIVITY_FOLLOW_FILE` and `D1_AH_ACTIVITY_TABLE` the knob does nothing and logs
//! nothing. With the knob on, a missing `D1_AH_WORLDS` or an unreadable playlist table stops the host
//! at startup rather than serving a half-resolved table. The default playlist path is relative to the
//! host's working directory (the repo root in the lab); set `D1_AH_PLAYLISTS` when starting elsewhere.
//!
//! The classes, tried in this order ([`classify`]):
//!
//! 1. **playlist** - the row's own hash is a playlist's `hash` in the matchmaking table. The first
//!    member (in the table's order) that has a bound world is served in its place, exactly as
//!    `D1_AH_ACTIVITY_REMAP` serves another activity (`launch X, run Y`). Strike membership is as the
//!    catalog infers it and the Crucible rotation is every map: both stand-ins. With no member bound
//!    nothing changes.
//! 2. **member** - the hash appears only inside some playlist's `activities`.
//! 3. **client-only** - credits, a cinematic, or a story row with no world: the client plays a video
//!    or launches another activity. Served with no world and no script.
//! 4. **unbound** - everything else. Row 8 (Patrol Cosmodrome) is never aliased to another patrol:
//!    its client definition names `cosmo_patrols_1`, which has no scenario in this build.
//!
//! No map or member is picked by anything other than the rule above.

use std::collections::{HashMap, HashSet};
use std::path::Path;

use anyhow::{anyhow, Context, Result};

use crate::generated::GeneratedWorlds;

/// One row of the client's activity table, as far as this module needs it.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ActivityRow {
    pub index: u16,
    pub hash: u32,
    pub name: String,
    pub ty: String,
    /// The bound world (`activities.tsv`'s `world` column), `None` for `-`.
    pub world: Option<String>,
}

/// One playlist of the matchmaking table.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Playlist {
    pub kind: String,
    /// Member activity hashes, in the table's order.
    pub members: Vec<u32>,
}

/// `matchmaking-playlists.tsv`: `hash kind max_or_teams team_size min_players activities name`.
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct Playlists {
    pub by_hash: HashMap<u32, Playlist>,
    /// Every hash that is a member of some playlist.
    pub members: HashSet<u32>,
}

fn hash_of(s: &str) -> Result<u32> {
    let s = s.trim();
    match s.strip_prefix("0x") {
        Some(h) => u32::from_str_radix(h, 16),
        None => s.parse(),
    }
    .map_err(|_| anyhow!("bad hash {s:?}"))
}

impl Playlists {
    pub fn parse(text: &str) -> Result<Self> {
        let mut out = Playlists::default();
        for line in text.lines().map(|l| l.trim_end_matches('\r')) {
            if line.is_empty() || line.starts_with('#') || line.starts_with("hash\t") {
                continue;
            }
            let f: Vec<&str> = line.split('\t').collect();
            if f.len() < 6 {
                return Err(anyhow!("playlist row has {} columns, want 7: {line:?}", f.len()));
            }
            let mut members = Vec::new();
            for m in f[5].split(',').filter(|m| !m.is_empty() && *m != "-") {
                let h = hash_of(m)?;
                members.push(h);
                out.members.insert(h);
            }
            out.by_hash.insert(hash_of(f[0])?, Playlist { kind: f[1].to_string(), members });
        }
        Ok(out)
    }
}

/// What a world-less activity is.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum NoWorld {
    /// Its hash is a playlist's. `member` is the first member with a bound world (its index).
    Playlist { hash: u32, kind: String, member: Option<u16> },
    /// A playlist's member, not itself a playlist.
    Member,
    /// Credits, a cinematic or a story row: the client plays a video or launches another activity.
    ClientOnly,
    /// No world and no playlist data.
    Unbound,
}

/// Classify an activity whose world-table entry has no world. Pure: `table` is every activity row
/// (the member lookup needs their worlds).
pub fn classify(row: &ActivityRow, playlists: &Playlists, table: &[ActivityRow]) -> NoWorld {
    if let Some(p) = playlists.by_hash.get(&row.hash) {
        let member = p
            .members
            .iter()
            .find_map(|h| table.iter().find(|r| r.hash == *h && r.world.is_some()))
            .map(|r| r.index);
        return NoWorld::Playlist { hash: row.hash, kind: p.kind.clone(), member };
    }
    if playlists.members.contains(&row.hash) {
        return NoWorld::Member;
    }
    if row.ty == "CREDITS" || row.ty.contains("CINEMATIC") || row.ty == "ACTIVITY_TYPE_STORY" {
        return NoWorld::ClientOnly;
    }
    NoWorld::Unbound
}

/// The `noworld:` log line for one classified row.
pub fn describe(row: &ActivityRow, class: &NoWorld, table: &[ActivityRow]) -> String {
    let (i, n) = (row.index, &row.name);
    match class {
        NoWorld::Playlist { hash, kind, member: Some(m) } => {
            let to = table.iter().find(|r| r.index == *m);
            format!(
                "noworld: {i} {n}: playlist {hash:#010x} ({kind}) -> member {m} {} ({}); membership as the catalog infers, Crucible rotation every map is a stand-in",
                to.map(|r| r.name.as_str()).unwrap_or("?"),
                to.and_then(|r| r.world.as_deref()).unwrap_or("?")
            )
        }
        NoWorld::Playlist { hash, kind, member: None } => {
            format!("noworld: {i} {n}: playlist {hash:#010x} ({kind}) with no member bound (stub)")
        }
        NoWorld::Member => format!("noworld: {i} {n}: a playlist member with no world (stub)"),
        NoWorld::ClientOnly => format!(
            "noworld: {i} {n}: the client table names no world (plays a video or launches another activity); served with no world and no script (stub)"
        ),
        NoWorld::Unbound => {
            let mut s = format!("noworld: {i} {n}: no world and no playlist data (stub)");
            if i == 8 {
                s.push_str("; the client definition names cosmo_patrols_1, which has no scenario in this build");
            }
            s
        }
    }
}

/// One world-less activity and what to do about it.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Resolution {
    pub index: u16,
    pub hash: u32,
    pub class: NoWorld,
    pub line: String,
    /// The activity index to serve in place of `index` (a playlist with a bound member).
    pub remap_to: Option<u16>,
}

/// Every world-less row of `table`, classified, in index order.
pub fn resolve(table: &[ActivityRow], playlists: &Playlists) -> Vec<Resolution> {
    let mut rows: Vec<&ActivityRow> = table.iter().filter(|r| r.world.is_none()).collect();
    rows.sort_by_key(|r| r.index);
    rows.into_iter()
        .map(|r| {
            let class = classify(r, playlists, table);
            let remap_to = match &class {
                NoWorld::Playlist { member, .. } => *member,
                _ => None,
            };
            Resolution { index: r.index, hash: r.hash, line: describe(r, &class, table), class, remap_to }
        })
        .collect()
}

/// The activity table: `generated`'s bindings plus the types from `activities.tsv` text.
pub fn rows_from(generated: &GeneratedWorlds, activities_tsv: &str) -> Vec<ActivityRow> {
    let types = crate::discord_status::parse_activities(activities_tsv);
    generated
        .activities
        .values()
        .map(|a| ActivityRow {
            index: a.index,
            hash: a.hash,
            name: a.name.clone(),
            ty: types.get(&a.index).map(|(_, t)| t.clone()).unwrap_or_default(),
            world: a.world.clone(),
        })
        .collect()
}

/// `D1_AH_NOWORLD_RESOLVE=1`.
pub fn knob_on() -> bool {
    std::env::var("D1_AH_NOWORLD_RESOLVE").is_ok_and(|v| v.trim() == "1")
}

/// Read `worlds_dir` (the `D1_AH_WORLDS` folder) and the playlist table and resolve every world-less row.
pub fn resolve_from(worlds_dir: &Path, playlists_path: &Path) -> Result<Vec<Resolution>> {
    let (rows, playlists) = load(worlds_dir, playlists_path)?;
    Ok(resolve(&rows, &playlists))
}

fn load(worlds_dir: &Path, playlists_path: &Path) -> Result<(Vec<ActivityRow>, Playlists)> {
    let generated = GeneratedWorlds::load(worlds_dir).map_err(|e| anyhow!("{e:#}"))?;
    let tsv = std::fs::read_to_string(worlds_dir.join("activities.tsv")).context("activities.tsv")?;
    let playlists = Playlists::parse(
        &std::fs::read_to_string(playlists_path).with_context(|| format!("{}", playlists_path.display()))?,
    )?;
    Ok((rows_from(&generated, &tsv), playlists))
}

/// `D1_AH_STRIKE_PLAYLISTS=1`: a strike playlist is served as one of its strikes.
pub fn strike_playlists_on() -> bool {
    std::env::var("D1_AH_STRIKE_PLAYLISTS").is_ok_and(|v| v.trim() == "1")
}

/// Each strike playlist of `table` -> the activities it can be served as: one per world, in the playlist's
/// order, only worlds in `scripted` unless the playlist has none. Where a strike has several versions the
/// first is taken (which one a playlist used is not in our data).
pub fn strike_playlists(table: &[ActivityRow], playlists: &Playlists, scripted: &HashSet<String>) -> HashMap<u32, Vec<u16>> {
    let by_hash: HashMap<u32, &ActivityRow> = table.iter().map(|r| (r.hash, r)).collect();
    playlists
        .by_hash
        .iter()
        .filter(|(h, p)| p.kind == "coop" && by_hash.get(h).is_some_and(|r| r.world.is_none()))
        .filter_map(|(&h, p)| {
            let mut seen = HashSet::new();
            let all: Vec<(&str, u16)> = p
                .members
                .iter()
                .filter_map(|m| by_hash.get(m).and_then(|r| r.world.as_deref().map(|w| (w, r.index))))
                .filter(|(w, _)| seen.insert(*w))
                .collect();
            let ours: Vec<u16> = all.iter().filter(|(w, _)| scripted.contains(*w)).map(|m| m.1).collect();
            let members = if ours.is_empty() { all.iter().map(|m| m.1).collect() } else { ours };
            (!members.is_empty()).then_some((h, members))
        })
        .collect()
}

/// [`strike_playlists`] from the folder of `D1_AH_WORLDS`, the playlist table and the worlds
/// `D1_SCRIPTS_DIR_FOR` (`world=folder;...`) has scripts for.
pub fn strike_playlists_from(worlds_dir: &Path, playlists_path: &Path, scripts_for: &str) -> Result<HashMap<u32, Vec<u16>>> {
    let (rows, playlists) = load(worlds_dir, playlists_path)?;
    let scripted = scripts_for.split(';').filter_map(|e| e.split_once('=')).map(|(w, _)| w.trim().to_string()).collect();
    Ok(strike_playlists(&rows, &playlists, &scripted))
}

/// The five Weekly Story playlists (`story-playlists.tsv`: `hash name member-hashes`) -> the story missions each
/// can be served as, filtered to `scripted` worlds like [`strike_playlists`].
pub fn story_playlists(table: &[ActivityRow], text: &str, scripted: &HashSet<String>) -> Result<HashMap<u32, Vec<u16>>> {
    let by_hash: HashMap<u32, &ActivityRow> = table.iter().map(|r| (r.hash, r)).collect();
    let mut out = HashMap::new();
    for line in text.lines().map(|l| l.trim_end_matches('\r')).filter(|l| !l.is_empty() && !l.starts_with('#')) {
        let f: Vec<&str> = line.split('\t').collect();
        if f.len() < 3 {
            return Err(anyhow!("story playlist row has {} columns, want 3: {line:?}", f.len()));
        }
        let mut all = Vec::new();
        for m in f[2].split(',') {
            let r = by_hash.get(&hash_of(m)?).ok_or_else(|| anyhow!("story playlist member {m} is not an activity"))?;
            if let Some(w) = &r.world {
                all.push((w.as_str(), r.index));
            }
        }
        let ours: Vec<u16> = all.iter().filter(|(w, _)| scripted.contains(*w)).map(|m| m.1).collect();
        let members: Vec<u16> = if ours.is_empty() { all.iter().map(|m| m.1).collect() } else { ours };
        if members.is_empty() {
            tracing::warn!("story playlist {} ({}): none of its missions has a world here; not served", f[0], f[1]);
        } else {
            out.insert(hash_of(f[0])?, members);
        }
    }
    Ok(out)
}

/// [`story_playlists`] from the folder of `D1_AH_WORLDS`, the fixture and the worlds `D1_SCRIPTS_DIR_FOR` has scripts for.
pub fn story_playlists_from(worlds_dir: &Path, path: &Path, scripts_for: &str) -> Result<HashMap<u32, Vec<u16>>> {
    let generated = GeneratedWorlds::load(worlds_dir).map_err(|e| anyhow!("{e:#}"))?;
    let tsv = std::fs::read_to_string(worlds_dir.join("activities.tsv")).context("activities.tsv")?;
    let text = std::fs::read_to_string(path).with_context(|| format!("{}", path.display()))?;
    let scripted = scripts_for.split(';').filter_map(|e| e.split_once('=')).map(|(w, _)| w.trim().to_string()).collect();
    story_playlists(&rows_from(&generated, &tsv), &text, &scripted)
}

/// The member instance `host` plays: the same for everyone who joins it, another one for the next.
pub fn pick_member(members: &[u16], host: u64) -> Option<u16> {
    let spread = host.wrapping_mul(0x9E37_79B9_7F4A_7C15) >> 32;
    members.get((spread % members.len().max(1) as u64) as usize).copied()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn a_strike_playlist_lists_each_scripted_strike_once() {
        let (table, playlists) = (
            vec![
                row(280, 0xA0, "Vanguard Legacy", "", None),
                row(343, 0xC0, "Clash", "", None),
                row(1, 1, "S", "", Some("strike_a")),
                row(2, 2, "S, harder", "", Some("strike_a")),
                row(3, 3, "T", "", Some("strike_b")),
                row(4, 4, "U", "", Some("strike_c")),
            ],
            Playlists::parse("0xa0\tcoop\t3\t-\t-\t1,2,3,4\tVanguard Legacy\n0xc0\tversus\t2\t6\t6\t1,3\tClash\n").unwrap(),
        );
        let scripts = |w: &[&str]| w.iter().map(|w| w.to_string()).collect();
        assert_eq!(strike_playlists(&table, &playlists, &scripts(&["strike_a", "strike_c"])), HashMap::from([(0xA0, vec![1, 4])]));
        assert_eq!(strike_playlists(&table, &playlists, &scripts(&[])), HashMap::from([(0xA0, vec![1, 3, 4])]), "none scripted: every strike");
    }

    #[test]
    fn a_story_playlist_lists_its_worlded_missions() {
        let table = vec![row(1, 1, "A", "", Some("m_a")), row(2, 2, "B", "", Some("m_b")), row(3, 0x50, "Weekly", "", None)];
        let none = HashSet::new();
        let got = story_playlists(&table, "# c\n0x50\tWeekly\t0x1,0x2\n", &none).unwrap();
        assert_eq!(got, HashMap::from([(0x50, vec![1, 2])]));
        assert_eq!(story_playlists(&table, "0x50\tW\t1,2\n", &HashSet::from(["m_b".to_string()])).unwrap()[&0x50], vec![2]);
        assert!(story_playlists(&table, "0x50\tW\t0x99\n", &none).is_err());
    }

    #[test]
    fn the_committed_story_playlists_are_the_five_with_worlded_members() {
        let root = std::path::Path::new(env!("CARGO_MANIFEST_DIR")).join("../../../fixtures/56578");
        let tsv = std::fs::read_to_string(root.join("worlds/activities.tsv")).unwrap();
        let by_hash: HashMap<u32, Vec<&str>> = tsv.lines().filter(|l| !l.starts_with('#')).skip(1).map(|l| l.split('\t').collect::<Vec<_>>()).map(|f| (hash_of(f[1]).unwrap(), f)).collect();
        let text = std::fs::read_to_string(root.join("activities/story-playlists.tsv")).unwrap();
        let five: HashSet<u32> = [0x0175695b, 0x01756958, 0x173ba7d1, 0x4298416e, 0x195e5ac9].into();
        let rows: Vec<Vec<&str>> = text.lines().filter(|l| !l.starts_with('#')).map(|l| l.split('\t').collect()).collect();
        assert_eq!(rows.iter().map(|r| hash_of(r[0]).unwrap()).collect::<HashSet<_>>(), five);
        for r in &rows {
            for m in r[2].split(',') {
                let a = &by_hash[&hash_of(m).unwrap()];
                assert!(a[3].contains("STORY") && a[4] != "-", "{m} in {}", r[1]);
            }
        }
    }

    #[test]
    fn an_instance_keeps_its_strike_and_the_next_ones_vary() {
        let m = [1u16, 3, 4, 9];
        let picks: HashSet<_> = (0..40u64).map(|i| pick_member(&m, 0xD1A0_0000_0000_0107 + i).unwrap()).collect();
        assert_eq!(picks.len(), 4);
        assert_eq!(pick_member(&m, 0xD1A0_0000_0000_0107), pick_member(&m, 0xD1A0_0000_0000_0107));
        assert_eq!(pick_member(&[], 7), None);
    }

    fn row(index: u16, hash: u32, name: &str, ty: &str, world: Option<&str>) -> ActivityRow {
        ActivityRow { index, hash, name: name.into(), ty: ty.into(), world: world.map(String::from) }
    }

    fn synthetic() -> (Vec<ActivityRow>, Playlists) {
        let table = vec![
            row(1, 0xa1, "Map A", "PVP", None), // a member with no world, listed first
            row(2, 0xa2, "Map B", "PVP", Some("world_b")),
            row(3, 0xa3, "Map C", "PVP", Some("world_c")),
            row(4, 0xb0, "Crucible List", "PVP", None),
            row(5, 0xb1, "Empty List", "PVP", None),
            row(6, 0xc1, "Intro Video", "STORY_CINEMATIC", None),
            row(7, 0xc2, "Credits", "CREDITS", None),
            row(8, 0xc3, "Story", "ACTIVITY_TYPE_STORY", None),
            row(9, 0xd1, "Nowhere", "ACTIVITY_TYPE_SOCIAL", None),
            row(10, 0xe1, "Orphan Member", "PVP", None),
        ];
        let p = Playlists::parse(
            "# c\nhash\tkind\tmax_or_teams\tteam_size\tmin_players\tactivities\tname\n\
             0xb0\tpvp\t6\t3\t2\t0xa1,0xa2,0xa3\tCrucible List\n\
             0xb1\tcoop\t3\t-\t-\t0xa1,0xe1\tEmpty List\n",
        )
        .unwrap();
        (table, p)
    }

    #[test]
    fn a_playlist_is_remapped_to_its_first_member_with_a_world() {
        let (t, p) = synthetic();
        let r = resolve(&t, &p);
        let pl = r.iter().find(|r| r.index == 4).unwrap();
        assert_eq!(pl.remap_to, Some(2), "member 0xa1 has no world, so 0xa2 is first");
        assert_eq!(
            pl.line,
            "noworld: 4 Crucible List: playlist 0x000000b0 (pvp) -> member 2 Map B (world_b); membership as the catalog infers, Crucible rotation every map is a stand-in"
        );
    }

    #[test]
    fn a_playlist_with_no_bound_member_changes_nothing() {
        let (t, p) = synthetic();
        let r = resolve(&t, &p);
        let pl = r.iter().find(|r| r.index == 5).unwrap();
        assert_eq!(pl.remap_to, None);
        assert!(pl.line.ends_with("with no member bound (stub)"), "{}", pl.line);
    }

    #[test]
    fn the_other_classes() {
        let (t, p) = synthetic();
        let r = resolve(&t, &p);
        let class = |i: u16| r.iter().find(|r| r.index == i).unwrap().class.clone();
        assert_eq!(class(1), NoWorld::Member);
        assert_eq!(class(10), NoWorld::Member);
        assert_eq!(class(6), NoWorld::ClientOnly);
        assert_eq!(class(7), NoWorld::ClientOnly);
        assert_eq!(class(8), NoWorld::ClientOnly);
        assert_eq!(class(9), NoWorld::Unbound);
        assert!(r.iter().all(|r| r.index == 4 || r.remap_to.is_none()));
        assert!(!r.iter().any(|r| r.index == 2 || r.index == 3), "rows with a world are not listed");
        assert!(r.iter().all(|r| r.line.starts_with("noworld: ")));
    }

    #[test]
    fn patrol_cosmodrome_is_never_aliased() {
        let t = vec![
            row(8, 0xd950510d, "Patrol Cosmodrome", "ACTIVITY_TYPE_EXPLORE", None),
            row(93, 0x1, "Patrol the Cosmodrome", "ACTIVITY_TYPE_EXPLORE", Some("patrol_deltas_com01")),
        ];
        let r = resolve(&t, &Playlists::default());
        assert_eq!(r.len(), 1);
        assert_eq!(r[0].class, NoWorld::Unbound);
        assert_eq!(r[0].remap_to, None);
        assert!(r[0].line.ends_with("cosmo_patrols_1, which has no scenario in this build"), "{}", r[0].line);
    }

    #[test]
    fn a_bad_playlist_row_is_an_error() {
        assert!(Playlists::parse("0x1\tcoop\t3\n").is_err());
        assert!(Playlists::parse("0xzz\tcoop\t3\t-\t-\t-\tx\n").is_err());
    }

    /// The committed tables: the real counts of what the knob handles (offline, from the fixtures).
    #[test]
    fn the_committed_tables_classify_every_worldless_row() {
        let root = Path::new(env!("CARGO_MANIFEST_DIR")).join("../../../fixtures/56578");
        let r = resolve_from(&root.join("worlds"), &root.join("activities/matchmaking-playlists.tsv"))
            .expect("committed tables");
        let n = |f: &dyn Fn(&NoWorld) -> bool| r.iter().filter(|x| f(&x.class)).count();
        let bound = n(&|c| matches!(c, NoWorld::Playlist { member: Some(_), .. }));
        let unbound_pl = n(&|c| matches!(c, NoWorld::Playlist { member: None, .. }));
        assert_eq!(
            (r.len(), bound, unbound_pl, n(&|c| *c == NoWorld::Member), n(&|c| *c == NoWorld::ClientOnly), n(&|c| *c == NoWorld::Unbound)),
            (119, 95, 0, 1, 15, 8)
        );
        // Every remap lands on a row with a world, and row 8 is left alone.
        let tsv = std::fs::read_to_string(root.join("worlds/activities.tsv")).unwrap();
        let g = GeneratedWorlds::load(&root.join("worlds")).unwrap();
        let table = rows_from(&g, &tsv);
        for x in &r {
            if let Some(to) = x.remap_to {
                assert!(table.iter().any(|t| t.index == to && t.world.is_some()), "{} -> {to}", x.index);
            }
        }
        let eight = r.iter().find(|x| x.index == 8).unwrap();
        assert_eq!((eight.class.clone(), eight.remap_to), (NoWorld::Unbound, None));
    }
}
