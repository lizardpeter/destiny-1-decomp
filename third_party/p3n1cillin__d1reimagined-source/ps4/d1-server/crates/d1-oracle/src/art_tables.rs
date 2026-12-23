// SPDX-FileCopyrightText: Copyright 2026 Destiny 1 Preservation Project
// SPDX-License-Identifier: GPL-2.0-or-later
//! The committed, package-free item tables a live equip needs (`ps4/fixtures/56578/items/`):
//! the art row per item and class, the item's default dyes, and a weapon's base stats. Generated
//! once from the owned packages by `d1-oracle art-arrangement fixtures`; read back through
//! [`crate::item_index`] when no packages are present.
//!
//! Every value comes from the item's own definition entry, which is found by world tag and
//! identity-checked by the item hash it carries at `+0x78`. An item whose definition does not
//! resolve is skipped and counted in the header, never filled in.

use std::collections::BTreeMap;

use crate::art_arrangement as art;
use crate::error::Result;
use crate::item_index::{
    self as ii, FIXTURE_ART_NAME, FIXTURE_DYES_NAME, FIXTURE_LOCKED_DYES_NAME,
    FIXTURE_WEAPON_STATS_NAME,
};
use crate::oodle::Content;

/// The definition's default-dye list class tag; the count sits 8 bytes before the tag, then one
/// `{u8 channel, u8 pad, u16 dye}` per dye.
const DEFINITION_DYE_LIST: u32 = 0x8080_101C;
/// The definition's art-arrangement list class tag.
const DEFINITION_ART_LIST: u32 = 0x8080_101A;
/// An equipment element holds six dye slots.
const DYE_SLOTS: usize = 6;

/// The default dyes `(channel, dye)` in an item definition's bytes; empty when it lists none.
/// A definition can hold two of these lists, which never disagree on a channel: a shader's default and
/// custom dyes (a third of the shaders name one dye in the first and all three in the second), or an
/// armour piece's locked and default dyes. So a channel the first leaves out is taken from the next.
pub fn definition_dyes(def: &[u8]) -> Vec<(u8, u16)> {
    let mut dyes: Vec<(u8, u16)> = Vec::new();
    for (_, list) in dye_lists(def) {
        for d in list {
            if dyes.len() < DYE_SLOTS && dyes.iter().all(|o| o.0 != d.0) {
                dyes.push(d);
            }
        }
    }
    dyes
}

/// The dyes a shader leaves alone. A definition names its lists in fields 16 bytes apart: the art
/// arrangements, one not read here, the locked dyes, then the default dyes.
pub fn locked_dyes(def: &[u8]) -> Vec<(u8, u16)> {
    let Some(art) = tags(def, DEFINITION_ART_LIST).find_map(|at| list_field(def, at)) else {
        return Vec::new();
    };
    dye_lists(def)
        .into_iter()
        .find(|(field, _)| field.is_some_and(|f| f == art + 0x20))
        .map(|(_, list)| list)
        .unwrap_or_default()
}

/// Every dye list in an item definition's bytes, in order, with the offset of the field naming it.
fn dye_lists(def: &[u8]) -> Vec<(Option<usize>, Vec<(u8, u16)>)> {
    tags(def, DEFINITION_DYE_LIST)
        .map(|at| {
            let count = u32::from_le_bytes(def[at - 8..at - 4].try_into().unwrap()) as usize;
            let list = def[(at + 8).min(def.len())..]
                .chunks_exact(4)
                .take(count.min(DYE_SLOTS))
                .map(|e| (e[0], u16::from_le_bytes([e[2], e[3]])))
                .collect();
            (list_field(def, at), list)
        })
        .collect()
}

/// Where a list's class tag occurs.
fn tags(def: &[u8], tag: u32) -> impl Iterator<Item = usize> + '_ {
    (8..def.len().saturating_sub(3)).filter(move |&at| def[at..at + 4] == tag.to_le_bytes())
}

/// The `{u64 count, i64 offset}` field whose offset, from its own position, leads to the list tagged at `at`.
fn list_field(def: &[u8], at: usize) -> Option<usize> {
    (0..at.saturating_sub(16)).step_by(4).find(|&f| {
        def[f..f + 8] == def[at - 8..at]
            && def[f + 8..f + 16] == ((at - 8 - (f + 8)) as i64).to_le_bytes()
    })
}

fn pairs(v: impl IntoIterator<Item = (u32, u32)>) -> String {
    let s: Vec<String> = v.into_iter().map(|(a, b)| format!("{a}:{b}")).collect();
    if s.is_empty() { "-".into() } else { s.join(",") }
}

/// Resolve the whole catalogue and render the three fixtures, keyed by file name. Nothing is
/// written here.
pub fn export(content: &mut Content, index: &ii::IndexTable) -> Result<BTreeMap<String, String>> {
    let sha16 = art::index_tsv_sha16(&index.path)?;
    let mut art_rows = Vec::new();
    let mut dyes = String::new();
    let mut locked = String::new();
    let mut stats = String::new();
    let (mut resolved, mut skipped, mut with_stats) = (0usize, 0usize, 0usize);
    for (ci, hash, tag) in index.rows_by_index() {
        let bytes = match content.entry_bytes_for_tag(tag) {
            Ok((_, _, _, b)) => b,
            Err(_) => {
                skipped += 1;
                continue;
            }
        };
        let Ok(def) = art::resolve_bytes(ci, hash, tag, &bytes) else {
            skipped += 1;
            continue;
        };
        let base = art::base_stat_list(&bytes).ok().flatten().unwrap_or_default();
        resolved += 1;
        art_rows.extend(art::rows_for(&def));
        dyes.push_str(&format!(
            "{ci}\t{}\n",
            pairs(definition_dyes(&bytes).into_iter().map(|(c, d)| (c as u32, d as u32)))
        ));
        let keep = locked_dyes(&bytes);
        if !keep.is_empty() {
            let keep = pairs(keep.into_iter().map(|(c, d)| (c as u32, d as u32)));
            locked.push_str(&format!("{ci}\t{keep}\n"));
        }
        if !base.is_empty() {
            with_stats += 1;
            stats.push_str(&format!("{ci}\t{}\n", pairs(base)));
        }
    }
    let src = ii::source();
    let header = |what: &str, extra: &str| {
        format!(
            "# {what}\n# GENERATED by d1-oracle art-arrangement fixtures - do not hand-edit.\n\
             # source: {}.pkg item definitions by world tag (item-content-index.tsv sha256[:16]={sha16}); \
             index entry {} sha256 {}\n\
             # {resolved} items resolved, {skipped} skipped (definition not found or identity check failed)\n\
             {extra}",
            src.package, src.entry, index.source_sha256
        )
    };
    let mut out = BTreeMap::new();
    // The art table keeps the ArtTable format; the extra provenance lines go ahead of its header row.
    let art_text = art::render_tsv(&art_rows, &sha16, "d1-oracle art-arrangement fixtures");
    let at = art_text.find("content_index\t").unwrap_or(0);
    let prov = header("full-catalogue art table (three rows per resolved item)", "")
        .lines()
        .skip(2)
        .map(|l| format!("{l}\n"))
        .collect::<String>();
    out.insert(
        FIXTURE_ART_NAME.to_string(),
        format!("{}{prov}{}", &art_text[..at], &art_text[at..]),
    );
    out.insert(
        FIXTURE_LOCKED_DYES_NAME.to_string(),
        header(
            "the dyes in item-default-dyes.tsv a shader leaves alone; items that have some",
            "content_index\tdyes\n",
        ) + &locked,
    );
    out.insert(
        FIXTURE_DYES_NAME.to_string(),
        header(
            "item dyes: definition lists 0x8080101C, 'channel:dye' pairs, '-' = lists none",
            "content_index\tdyes\n",
        ) + &dyes,
    );
    out.insert(
        FIXTURE_WEAPON_STATS_NAME.to_string(),
        header(
            &format!(
                "item base stats: definition +0x50 list, 'stat:value' pairs; {with_stats} items carry one, others omitted"
            ),
            "content_index\tstats\n",
        ) + &stats,
    );
    Ok(out)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::item_index::ArtTable;

    /// The committed tables are build 56578's; under another build these checks do not apply.
    fn is_56578() -> bool {
        ii::is_56578()
    }

    #[test]
    fn dye_scan_reads_the_list_after_its_class_tag() {
        let mut d = vec![0u8; 64];
        d[8..12].copy_from_slice(&2u32.to_le_bytes());
        d[16..20].copy_from_slice(&DEFINITION_DYE_LIST.to_le_bytes());
        d[24..28].copy_from_slice(&[3, 0, 0x34, 0x12]);
        d[28..32].copy_from_slice(&[5, 0, 0x78, 0x56]);
        assert_eq!(definition_dyes(&d), vec![(3, 0x1234), (5, 0x5678)]);
        assert!(definition_dyes(&[0u8; 32]).is_empty());
    }

    #[test]
    fn a_channel_the_first_dye_list_leaves_out_comes_from_the_second() {
        let mut d = Vec::new();
        for list in [&[(0u8, 10u16)][..], &[(0, 99), (1, 11), (2, 12)]] {
            d.extend_from_slice(&(list.len() as u32).to_le_bytes());
            d.extend_from_slice(&[0; 4]);
            d.extend_from_slice(&0x8080_101Cu32.to_le_bytes());
            d.extend_from_slice(&[0; 4]);
            for &(ch, dye) in list {
                d.extend_from_slice(&[ch, 0]);
                d.extend_from_slice(&dye.to_le_bytes());
            }
        }
        assert_eq!(definition_dyes(&d), [(0, 10), (1, 11), (2, 12)]);
    }

    #[test]
    fn the_locked_dyes_are_the_list_two_fields_after_the_art_list() {
        // Fields art, unread, locked, default at 0, 16, 32, 48; then two lists, one element each.
        let build = |dye_field: usize| {
            let mut d = vec![0u8; 64];
            for (field, tag, element) in
                [(dye_field, DEFINITION_DYE_LIST, [1u8, 0, 11, 0]), (0, DEFINITION_ART_LIST, [0xFF, 0, 9, 0])]
            {
                let list = d.len();
                d[field] = 1;
                d[field + 8] = (list - (field + 8)) as u8;
                d.extend_from_slice(&1u64.to_le_bytes());
                d.extend_from_slice(&tag.to_le_bytes());
                d.extend_from_slice(&[0; 4]);
                d.extend_from_slice(&element);
                d.extend_from_slice(&[0; 4]);
            }
            d
        };
        assert_eq!(locked_dyes(&build(32)), [(1, 11)]);
        assert!(locked_dyes(&build(48)).is_empty(), "default dyes");
        assert_eq!(definition_dyes(&build(32)), [(1, 11)]);
    }

    #[test]
    fn committed_art_fixture_parses_and_resolves_gjallarhorn() {
        if !is_56578() {
            eprintln!("SKIP: the committed tables are build 56578's");
            return;
        }
        let path = ii::fixture_file(FIXTURE_ART_NAME).expect("committed art fixture");
        let t = ArtTable::load(&path).expect("fixture loads");
        assert_eq!(t.len(), 8609 * 3);
        let (ci, want) = ii::source().art_pin;
        assert_eq!(ci, 6323);
        assert_eq!(t.arrangement_for(6323, 1), Some(1229));
        assert_eq!(t.arrangement_for(ci, 1), Some(want));
        // The Khvostov (content 3598): art 2364, weapon object 19.
        assert_eq!(t.arrangement_for(3598, 0), Some(2364));
        assert_eq!(t.weapon_object_for(3598), Some(19));
    }

    #[test]
    fn load_default_falls_back_to_the_fixture_with_no_packages() {
        if !is_56578() {
            eprintln!("SKIP: the committed tables are build 56578's");
            return;
        }
        // A fresh checkout has no generated capture-rig table; one that does would answer from it.
        let mut dir = std::env::current_dir().unwrap();
        loop {
            if dir.join(ii::source().art_path).exists() {
                eprintln!("SKIP: a generated table exists at {}", dir.display());
                return;
            }
            if !dir.pop() {
                break;
            }
        }
        let empty = std::env::temp_dir().join(format!("d1-empty-pkgs-{}", std::process::id()));
        std::fs::create_dir_all(&empty).unwrap();
        std::env::set_var("D1_PKGDIR", &empty);
        let t = ArtTable::load_default().expect("loads from the committed fixture");
        let _ = std::fs::remove_dir_all(&empty);
        assert_eq!(t.arrangement_for(6323, 1), Some(1229));
    }

    #[test]
    fn fixture_dyes_and_stats_have_the_khvostov() {
        if !is_56578() {
            eprintln!("SKIP: the committed tables are build 56578's");
            return;
        }
        let dyes = ii::default_dyes_from_fixture(3598).expect("khvostov dyes");
        assert!(!dyes.is_empty());
        let stats = ii::weapon_base_stats_from_fixture(3598).expect("khvostov stats");
        assert!(!stats.is_empty());
        // The orbit loadout's Thousand Yard Stare (hash 0x658D9391 -> content 5263): the peer's weapon
        // tables take these pairs in definition order (at most 16); stat 28 must be there, nonzero.
        let index = ii::IndexTable::load(&ii::fixture_file("item-content-index.tsv").unwrap()).unwrap();
        let tys = index.index_of(0x658D_9391).expect("thousand yard stare");
        assert_eq!(tys, 5263);
        let s = ii::weapon_base_stats_from_fixture(tys).expect("its stats");
        assert!(s.len() <= 16);
        assert!(s.iter().any(|&(k, v)| k == 28 && v != 0), "{s:?}");
        assert_eq!(ii::default_dyes_from_fixture(0), Some(Vec::new()));
        assert_eq!(ii::default_dyes_from_fixture(u16::MAX), None);
    }

    /// With the packages present, the fixture says what the package path says, for every item
    /// (not a sample): art rows, dyes and base stats.
    #[test]
    fn fixtures_match_the_package_path() {
        if !is_56578() {
            eprintln!("SKIP: the committed tables are build 56578's");
            return;
        }
        let Ok(mut c) = Content::open_default() else {
            eprintln!("SKIP: no packages ($D1_PKGDIR) - the fixture-vs-package comparison needs them");
            return;
        };
        let index = ii::IndexTable::load_default().expect("index");
        let art_t = ArtTable::load(&ii::fixture_file(FIXTURE_ART_NAME).unwrap()).unwrap();
        // Items the existing tests and the Khvostov grant cover, plus a spread of the catalogue.
        let mut cis = vec![3598u16, 6323, 6514, 1512, 2364, 5263];
        cis.extend((0..8609u16).step_by(97));
        for ci in cis {
            let (hash, tag) = index.by_index(ci).expect("in index");
            let (_, _, _, bytes) = c.entry_bytes_for_tag(tag).expect("def");
            let def = art::resolve_bytes(ci, hash, tag, &bytes).expect("resolves");
            for cls in 0..3u8 {
                assert_eq!(art_t.arrangement_for(ci, cls), def.per_class[cls as usize], "art {ci}/{cls}");
            }
            assert_eq!(art_t.equip_slot_for(ci), def.equip_slot.filter(|s| *s != 0xFF).map(usize::from));
            assert_eq!(art_t.weapon_object_for(ci), def.weapon_object.filter(|w| *w != 0xFFFF));
            assert_eq!(
                ii::default_dyes_from_fixture(ci),
                Some(definition_dyes(&bytes)),
                "dyes {ci}"
            );
            let base: Vec<(u8, u32)> = art::base_stat_list(&bytes)
                .unwrap()
                .unwrap_or_default()
                .into_iter()
                .filter_map(|(k, v)| Some((u8::try_from(k).ok()?, v)))
                .collect();
            assert_eq!(ii::weapon_base_stats_from_fixture(ci).unwrap_or_default(), base, "stats {ci}");
        }
    }
}
