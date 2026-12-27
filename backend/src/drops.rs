//! Gear drops at the end of an activity (rewards::activity_event, Completed).
//!
//! Bungie's loot tables, reward bundles and count policies are server data that neither the
//! client packages nor the public manifest carry (docs/investment.md, "What the client packages
//! lack"; docs/bungie-manifest.md). What is real here: the activity's level (the manifest's
//! activity row, through the activity table's hash), the items' level, quality and required
//! level ranges per source (`item_sources.tsv`), and the instance each item gets (grid instance
//! init, gear::make_instance). What is ours, a **placeholder** for testing: one drop per
//! completion, picked with equal weight among the weapons and armour (Uncommon to Legendary)
//! the character's class can use that have a source within LEVEL_SPREAD of the activity's level.

use crate::gear::{by_hash, items};
use std::collections::HashMap;
use std::sync::OnceLock;

/// PLACEHOLDER: how far a source's level may be from the activity's.
pub const LEVEL_SPREAD: i32 = 2;
/// How many items of one gear bucket a character carries, the equipped one included: the bucket
/// table's section size (inventory::buckets; 10 for every weapon and armour bucket). A drop into
/// a full section would go to the postmaster, whose location is not traced: it is not made.
#[cfg(test)]
pub const SLOT_CAPACITY: usize = 10;
/// Weapon and armour slot codes (gear::Item::slot).
const GEAR_SLOTS: [u8; 8] = [2, 3, 4, 7, 8, 9, 10, 11];

/// A source of an item (item_sources.tsv): its level and its quality and required level ranges.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Source {
    pub level: i32,
    pub quality: (i32, i32),
    pub required: (i32, i32),
}

fn sources() -> &'static HashMap<u32, Vec<Source>> {
    static S: OnceLock<HashMap<u32, Vec<Source>>> = OnceLock::new();
    S.get_or_init(|| {
        let mut out: HashMap<u32, Vec<Source>> = HashMap::new();
        let text = include_str!("../../analysis/bungie-manifest/item_sources.tsv");
        for line in text.lines().skip(1) {
            let f: Vec<&str> = line.split('\t').collect();
            let n = |i: usize| f.get(i).and_then(|v| v.parse::<i32>().ok());
            if let (Some(item), Some(level), Some(q0), Some(q1), Some(r0), Some(r1)) =
                (f[0].parse::<u32>().ok(), n(2), n(3), n(4), n(5), n(6))
            {
                out.entry(item).or_default().push(Source { level, quality: (q0, q1), required: (r0, r1) });
            }
        }
        out
    })
}

/// The hash of an activity (its row in the activity table).
pub fn activity_hash(activity: i32) -> Option<u32> {
    static H: OnceLock<HashMap<i32, u32>> = OnceLock::new();
    H.get_or_init(|| {
        include_str!("../../analysis/ps4-0133/activities/activities.tsv")
            .lines()
            .filter(|l| !l.starts_with('#'))
            .skip(1)
            .filter_map(|l| {
                let f: Vec<&str> = l.split('\t').collect();
                Some((f.first()?.parse().ok()?, u32::from_str_radix(f.get(1)?, 16).ok()?))
            })
            .collect()
    })
    .get(&activity)
    .copied()
}

/// The level of an activity (its row in the activity table): the manifest's level for the row's
/// hash.
pub fn activity_level(activity: i32) -> Option<i32> {
    static L: OnceLock<HashMap<i32, i32>> = OnceLock::new();
    L.get_or_init(|| {
        let manifest: HashMap<u32, i32> = include_str!("../../analysis/bungie-manifest/activities.tsv")
            .lines()
            .skip(1)
            .filter_map(|l| {
                let f: Vec<&str> = l.split('\t').collect();
                Some((f.first()?.parse().ok()?, f.get(2)?.parse().ok()?))
            })
            .collect();
        include_str!("../../analysis/ps4-0133/activities/activities.tsv")
            .lines()
            .filter(|l| !l.starts_with('#'))
            .skip(1)
            .filter_map(|l| {
                let f: Vec<&str> = l.split('\t').collect();
                let hash = u32::from_str_radix(f.get(1)?, 16).ok()?;
                Some((f.first()?.parse().ok()?, *manifest.get(&hash)?))
            })
            .collect()
    })
    .get(&activity)
    .copied()
}

/// The gear a character of `class` (0 Titan, 1 Hunter, 2 Warlock) can use in these slots and tiers, each item with its source
/// nearest `level`.
fn gear_near(class: i64, level: i32, slots: &[u8], tiers: std::ops::RangeInclusive<u8>) -> Vec<(u32, Source)> {
    let class = ["titan", "hunter", "warlock"].get(class as usize).copied();
    let mut out: Vec<(u32, Source)> = items()
        .iter()
        .filter(|it| it.slot.is_some_and(|s| slots.contains(&s)) && it.talent_grid.is_some())
        .filter(|it| it.tier.is_some_and(|t| tiers.contains(&t)))
        .filter(|it| it.class.is_none() || it.class.as_deref() == class)
        .filter_map(|it| Some((it.hash, *sources().get(&it.hash)?.iter().min_by_key(|s| ((s.level - level).abs(), -s.level))?)))
        .collect();
    out.sort_by_key(|(h, _)| *h);
    out
}

/// The items a character of `class` may get at an activity of `level`.
pub fn candidates(class: i64, level: i32) -> Vec<(u32, Source)> {
    let mut out = gear_near(class, level, &GEAR_SLOTS, 2..=4);
    out.retain(|(_, s)| (s.level - level).abs() <= LEVEL_SPREAD);
    out
}

/// An item made of a source: its level, a quality in its range, its required level.
fn made(a: &mut crate::account::Account, offset: i64, (hash, source): (u32, Source), unlocks: &dyn crate::progression::UnlockState,
        rng: &mut u32) -> Result<crate::account::Item, String> {
    let mut item = crate::account::new_item(a, offset, hash);
    crate::gear::make_instance(&mut item, unlocks)?;
    let (q0, q1) = source.quality;
    let quality = q0 + ((next(rng) as i64 * (q1 - q0 + 1).max(1) as i64) >> 16) as i32;
    let rep = item.reported.get_or_insert_default();
    (rep.item_level, rep.quality_level, rep.equip_level) = (source.level, quality, source.required.0);
    Ok(item)
}

/// What an engram decodes into. The outcome was the server's; which items is a **placeholder** like a completion's drop: with equal
/// weight among the gear of the engram's slot and tier the character's class can use, at the sources nearest its level (none far
/// above it: LEVEL_SPREAD). None: there is no such item.
pub fn decoded(a: &mut crate::account::Account, offset: i64, character: usize, (slot, tier): (u8, u8), level: i32,
               unlocks: &dyn crate::progression::UnlockState, rng: &mut u32) -> Result<Option<crate::account::Item>, String> {
    let class = crate::invest::creation_class(&a.characters[character].creation);
    let mut pool = gear_near(class, level, &[slot], tier..=tier);
    // what it can wear soon, when there is any
    if pool.iter().any(|(_, s)| s.required.0 <= level + LEVEL_SPREAD) {
        pool.retain(|(_, s)| s.required.0 <= level + LEVEL_SPREAD);
    }
    let nearest = pool.iter().map(|(_, s)| (s.level - level).abs()).min().unwrap_or(0);
    pool.retain(|(_, s)| (s.level - level).abs() <= nearest + LEVEL_SPREAD);
    if pool.is_empty() {
        return Ok(None);
    }
    let pick = pool[(next(rng) as usize * pool.len()) >> 16];
    made(a, offset, pick, unlocks, rng).map(Some)
}

fn next(rng: &mut u32) -> u32 {
    *rng = rng.wrapping_mul(0x19660d).wrapping_add(0x3c6ef35f);
    *rng >> 16
}

/// The drop for a completion of `activity` by `ch`, drawn from `rng`: an item made with its new
/// instance and the source's level, a quality in the source's range and its required level.
/// None: the activity has no level, or nothing fits. An item whose section is full goes to the
/// postmaster's Lost Items ([`Place::LostItems`]); with that full too there is no drop (what the
/// servers did then is not known).
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Place {
    Carried,
    LostItems,
}

pub fn completion_drop(
    a: &mut crate::account::Account,
    offset: i64,
    character: usize,
    activity: i32,
    unlocks: &dyn crate::progression::UnlockState,
    rng: &mut u32,
) -> Result<Option<(crate::account::Item, Place)>, String> {
    let Some(level) = activity_level(activity) else { return Ok(None) };
    let class = crate::invest::creation_class(&a.characters[character].creation);
    let pool = candidates(class, level);
    if pool.is_empty() {
        return Ok(None);
    }
    let (hash, source) = pool[(next(rng) as usize * pool.len()) >> 16];
    let place = if crate::inventory::room(&a.characters[character].items, hash) >= 1 {
        Place::Carried
    } else if crate::inventory::lost_items_room(&a.characters[character].lost_items) {
        Place::LostItems
    } else {
        let bucket = by_hash(hash).map(|r| r.bucket);
        tracing::info!("drops: item {hash} not made: bucket {bucket:?} and Lost Items full");
        return Ok(None);
    };
    let item = made(a, offset, (hash, source), unlocks, rng)?;
    Ok(Some((item, place)))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn activity_levels_and_pools() {
        // the prologue, A Guardian Rises, is level 1 in the manifest (row by its hash)
        let prologue = include_str!("../../analysis/ps4-0133/activities/activities.tsv")
            .lines()
            .find(|l| l.split('\t').nth(1) == Some(&format!("{:08x}", 1846390409u32)[..]))
            .and_then(|l| l.split('\t').next()?.parse::<i32>().ok())
            .expect("the prologue's row");
        assert_eq!(activity_level(prologue), Some(1));
        for class in 0..3 {
            for level in [1, 8, 20, 40] {
                let pool = candidates(class, level);
                assert!(!pool.is_empty(), "class {class} level {level}");
                for (hash, s) in &pool {
                    assert!((s.level - level).abs() <= LEVEL_SPREAD);
                    let row = by_hash(*hash).unwrap();
                    let want = ["titan", "hunter", "warlock"][class as usize];
                    assert!(row.class.as_deref().is_none_or(|c| c == want), "{hash} is {:?}", row.class);
                    assert!(row.tier.is_some_and(|t| (2..=4).contains(&t)));
                }
            }
        }
    }

    /// A level-20 activity's drop for a new Warlock: a Warlock or any-class weapon or armour piece
    /// with the source's level and required level, a quality in its range and a grid instance;
    /// to Lost Items once the slot holds SLOT_CAPACITY items, and none once those are 20.
    #[test]
    fn a_completion_drops_gear() {
        for code in GEAR_SLOTS {
            assert_eq!(crate::inventory::bucket(code).map(|b| b.entries), Some(SLOT_CAPACITY));
        }
        let (rh, gh, ch) = crate::appearance::hashes_of(1, 1, 2).unwrap();
        let look = crate::appearance::first_look(1, 1).unwrap();
        let mut w = crate::invest::BitWriter::default();
        crate::invest::encode(&mut w, crate::invest::TYPE_CREATE_REQUEST, &crate::appearance::creation_request(rh, gh, ch, &look).unwrap());
        let creation: String = w.finish().iter().map(|x| format!("{x:02x}")).collect();
        let mut a: crate::account::Account =
            serde_json::from_value(serde_json::json!({"characters": [{"id": 7, "creation": creation}]})).unwrap();
        let activity = (0..700).find(|&i| activity_level(i) == Some(20)).expect("a level-20 activity");
        let state = crate::rewards::unlock_state(&[], 1500000000);
        let mut made = 0;
        for seed in 0..300u32 {
            let mut rng = seed;
            let Some((item, place)) = completion_drop(&mut a, 0, 0, activity, &state, &mut rng).unwrap() else { continue };
            let row = by_hash(item.hash).unwrap();
            assert!(row.class.as_deref().is_none_or(|c| c == "warlock"));
            let s = candidates(2, 20).into_iter().find(|(h, _)| *h == item.hash).unwrap().1;
            let rep = item.reported.as_ref().unwrap();
            assert_eq!((rep.item_level, rep.equip_level), (s.level, s.required.0));
            assert!((s.quality.0..=s.quality.1).contains(&rep.quality_level));
            assert!(rep.rolls.is_some() && !rep.nodes.is_empty());
            made += 1;
            if place == Place::LostItems {
                let full = by_hash(item.hash).map(|r| r.bucket).unwrap();
                assert_eq!(a.characters[0].items.iter().filter(|i| by_hash(i.hash).map(|r| r.bucket) == Some(full)).count(), SLOT_CAPACITY,
                           "Lost Items only for a full section");
                a.characters[0].lost_items.push(item);
            } else {
                a.characters[0].items.push(item);
            }
        }
        assert!(made > 0);
        assert_eq!(a.characters[0].lost_items.len(), 20, "Lost Items filled, and no more");
        let mut slots: HashMap<Option<u8>, usize> = HashMap::new();
        for i in &a.characters[0].items {
            *slots.entry(by_hash(i.hash).and_then(|r| r.slot)).or_default() += 1;
        }
        assert!(slots.values().all(|&n| n <= SLOT_CAPACITY), "{slots:?}");
        assert!(slots.values().any(|&n| n == SLOT_CAPACITY), "no slot filled: {slots:?}");
    }
}
