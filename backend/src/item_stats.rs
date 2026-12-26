//! The client's own numbers for an item instance, and the roll bytes that give the stats
//! Bungie.net reports.
//!
//! `0026fa00` (item definition, item object, stat) is the sum of
//! - the instance's talent grid (`00286ce0`): every stat entry for that stat on the steps the
//!   grid iterator visits (`00282790`: activated nodes; a node that advances step by step gives
//!   each activated step, a random pick only the picked one), in the variant `00284240` picks
//!   (a node with one step and a roll byte: `roll byte % variants`; otherwise the last variant
//!   of the node's first step), weighted by the entry's minimum, or between its minimum and
//!   maximum by `roll byte / 255` when the entry names a roll byte;
//! - the definition's own stats (definition +0x50), each with weight 1;
//! each through `00281a20`: a fixed value times the weight, or, when the value is 0, the stat's
//! curve at `level + (quality + grid bonus) / 10`, times the share of the item's equipment slot
//! (for the stats that are split over the armour slots), times the weight. Each term is
//! truncated to an integer on its own.
//!
//! The stat table (investment root +0x448, 16-byte rows {u32 hash, u8 split by slot, i64
//! relative}) points to each stat's curves: +0x00 the integer table {i32 level, i32 value},
//! +0x10 the float table that turns the quality sum into levels {i32, f32}, +0x20 the slot
//! shares {u8, i8 equipment slot row, i16 weight}.

use crate::gear::{Grid, GridNode, Item, Variant};
use crate::progression::{tag, tag_array, u32_at};
use std::sync::OnceLock;

struct Curve {
    ints: Vec<(i32, f32)>,
    floats: Vec<(i32, f32)>,
    shares: Vec<(i8, i16)>,
    split: bool,
}

fn i32_at(b: &[u8], o: usize) -> i32 {
    u32_at(b, o) as i32
}

/// The curves of each stat table row (None: the row has none).
fn curves() -> &'static [Option<Curve>] {
    static T: OnceLock<Vec<Option<Curve>>> = OnceLock::new();
    T.get_or_init(|| {
        let b = tag(0x448);
        let (n, s) = tag_array(b, 8);
        (0..n.max(0) as usize)
            .map(|i| {
                let row = s + 16 * i;
                let rel = i64::from_le_bytes(b[row + 8..row + 16].try_into().unwrap());
                if rel == 0 {
                    return None;
                }
                let c = (row as i64 + 8 + rel) as usize;
                let list = |at: usize, each: &dyn Fn(usize) -> (i32, f32)| {
                    let (n, s) = tag_array(b, at);
                    (0..n.max(0) as usize).map(|k| each(s + 8 * k)).collect::<Vec<_>>()
                };
                let (n, s) = tag_array(b, c + 0x20);
                Some(Curve {
                    ints: list(c, &|p| (i32_at(b, p), i32_at(b, p + 4) as f32)),
                    floats: list(c + 0x10, &|p| (i32_at(b, p), f32::from_bits(u32_at(b, p + 4)))),
                    shares: (0..n.max(0) as usize).map(|k| (b[s + 4 * k + 1] as i8, i16::from_le_bytes([b[s + 4 * k + 2], b[s + 4 * k + 3]]))).collect(),
                    split: b[row + 4] != 0,
                })
            })
            .collect()
    })
}

/// A curve table at `x` (01017530 / 01017640): clamped to its ends, linear between two points.
fn at(points: &[(i32, f32)], x: f32) -> f32 {
    let (Some(first), Some(last)) = (points.first(), points.last()) else { return 0.0 };
    let x = if x - (first.0 as f32) < 0.0 { first.0 as f32 } else { x };
    let x = if x - (last.0 as f32) < 0.0 { x } else { last.0 as f32 };
    if x <= first.0 as f32 {
        return first.1;
    }
    if last.0 as f32 <= x {
        return last.1;
    }
    let mut y = 0.0;
    for w in points.windows(2) {
        let (x0, x1) = (w[0].0 as f32, w[1].0 as f32);
        if x0 <= x && x < x1 {
            y = w[0].1 + (w[1].1 - w[0].1) * ((x - x0) / (w[1].0 - w[0].0) as f32);
        }
    }
    y
}

/// An item instance as the client holds it.
pub struct Instance<'a> {
    pub item: &'a Item,
    pub grid: Option<&'a Grid>,
    pub level: i32,
    pub quality: i32,
    pub nodes: [u8; 36],
    pub rolls: [u8; 8],
}

/// The variant 00284240 picks for a node.
fn variant(node: &GridNode, rolls: &[u8; 8]) -> i64 {
    let first = node.variants.first().copied().unwrap_or(0);
    match node.roll {
        Some(r) if node.steps == 1 && r >= 0 => rolls[r as usize] as i64 % first.max(1),
        _ if node.steps > 0 => (first as i8 as i64) - 1,
        _ => -1,
    }
}

/// What the grid iterator (00282790) visits: (node, step, what the picked variant gives).
fn visited<'a>(i: &'a Instance) -> impl Iterator<Item = &'a Variant> + 'a {
    let grid = i.grid.map(|g| g.nodes.as_slice()).unwrap_or_default();
    grid.iter().enumerate().flat_map(move |(n, node)| {
        let byte = i.nodes[n] as usize;
        let steps = if node.roll.is_none() || node.steps < 2 { 0..byte.min(node.steps) } else { byte.saturating_sub(1)..byte.min(node.steps) };
        let v = variant(node, &i.rolls);
        steps.filter_map(move |s| {
            // the pick must be one of this step's variants
            let count = node.variants.get(s).copied().unwrap_or(0);
            (v >= 0 && v < count).then(|| node.gives.get(&(s, v as usize))).flatten()
        })
    })
}

/// The perk table rows of the variants the grid iterator visits.
pub fn variant_perks(i: &Instance) -> Vec<u16> {
    visited(i).flat_map(|v| v.perks.iter().copied()).collect()
}

/// The grid's level bonus (00286770).
pub fn bonus(i: &Instance) -> i16 {
    visited(i).fold(0i16, |a, v| a.wrapping_add(v.bonus))
}

/// One term (00281a20).
fn term(weight: f32, i: &Instance, bonus: i16, stat: i8, fixed: i32) -> i32 {
    if fixed != 0 {
        return (fixed as f32 * weight) as i32;
    }
    let Some(Some(c)) = curves().get(stat as usize) else { return 0 };
    let levels = at(&c.floats, (i.quality + bonus as i32) as f32);
    let value = at(&c.ints, levels + i.level as f32);
    let mut share = 1.0f32;
    if c.split {
        match i.item.equipment_row {
            None => share = if c.shares.is_empty() { 1.0 } else { 0.0 },
            Some(row) => {
                let total: f32 = c.shares.iter().map(|s| s.1 as f32).sum();
                if !c.shares.is_empty() && total != 0.0 {
                    // the last entry of the slot, as the client's loop leaves it
                    share = c.shares.iter().rev().find(|s| s.0 as i64 == row).map_or(0.0, |s| s.1 as f32 / total);
                }
            }
        }
    }
    (value * share * weight) as i32
}

/// The item's value of a stat table row (0026fa00).
pub fn stat(i: &Instance, stat: i8) -> i32 {
    let bonus = bonus(i);
    let mut total = 0i32;
    if i.grid.is_some() {
        for v in visited(i) {
            for e in v.stats.iter().filter(|e| e.stat == stat) {
                let weight = if e.roll >= 0 { e.min + (e.max - e.min) * (i.rolls[e.roll as usize & 7] as f32 / 255.0) } else { e.min };
                total = total.wrapping_add(term(weight, i, bonus, stat, e.fixed));
            }
        }
    }
    // (the definition's stats count only for a row the stat table has)
    if curves().get(stat as usize).is_some() {
        for value in i.item.stats.iter().filter(|p| p[0] == stat as i64) {
            total = total.wrapping_add(term(1.0, i, bonus, stat, value[1] as i32));
        }
    }
    total
}

/// What a character's stats are with these items worn: (stat table row, value), for the rows that are a character's
/// (kind, +0x04, 0 or 1; 2 is a weapon's own or a defense). A stat is the sum of what the worn items have of it (0026fb60).
/// The ones of kind 0, which is Light, are an average (00281930, 00281d80): each item counts with its slot's weight, and
/// the sum is divided by the weights of the slots that are open. The game never works this out for the player it spawns: it
/// takes the loadout's word (gear::loadout_value).
pub fn character_stats(items: &[crate::account::Item], state: &dyn crate::progression::UnlockState) -> Vec<(i8, i32)> {
    let b = tag(0x448);
    let (n, s) = tag_array(b, 8);
    let open = |slot: i8| {
        let e = crate::gear::slot_unlock(slot as i64);
        e.is_empty() || crate::progression::holds(&e, state).unwrap_or(false)
    };
    let worn: Vec<_> = items.iter().filter(|i| i.equipped).filter_map(|i| Some((i, crate::gear::by_hash(i.hash)?))).collect();
    let value = |row: i8, (it, item): &(&crate::account::Item, &'static Item)| {
        let grid = item.talent_grid.and_then(|g| crate::gear::grids().get(g as usize));
        let reported = it.reported.as_ref();
        let (nodes, rolls) = reported.zip(grid).and_then(|(r, g)| crate::gear::instance_of(item, g, r).ok()).unwrap_or(([0; 36], [0; 8]));
        let (level, quality) = reported.map_or((0, 0), |r| (r.item_level, r.quality_level));
        stat(&Instance { item, grid, level, quality, nodes, rolls }, row)
    };
    let kind = |row: usize| b[s + 16 * row + 4];
    (0..n.max(0) as usize).filter(|&row| kind(row) < 2).map(|row| {
        let weights: &[(i8, i16)] = curves()[row].as_ref().map_or(&[], |c| &c.shares);
        if kind(row) == 1 {
            return (row as i8, worn.iter().map(|w| value(row as i8, w)).sum());
        }
        let weight = |slot: i64| weights.iter().filter(|w| w.0 as i64 == slot && open(w.0)).map(|w| w.1 as i32).sum::<i32>();
        let sum: i32 = worn.iter().filter_map(|w| Some(weight(w.1.equipment_row?) * value(row as i8, w))).sum();
        let all: i32 = weights.iter().filter(|w| open(w.0)).map(|w| w.1 as i32).sum();
        (row as i8, if all > 0 { sum / all } else { sum })
    }).collect()
}

/// The instance for the node states and stats Bungie.net reports: node bytes, and roll bytes
/// that give every node its variant and, where a roll byte weights a stat, the reported value.
/// Returns the instance's bytes and the stat rows whose reported value no roll byte gives
/// (Bungie.net shows weapon stats through a display table, so only stats a roll byte
/// weights are compared).
pub fn solve(item: &Item, grid: &Grid, level: i32, quality: i32, nodes: &[(bool, i32, i32)], reported: &[(u32, i32)]) -> Result<([u8; 36], [u8; 8], Vec<i8>), String> {
    let (bytes, wanted) = crate::gear::node_bytes(grid, nodes)?;
    let mut i = Instance { item, grid: Some(grid), level, quality, nodes: bytes, rolls: [0; 8] };
    for (r, w) in wanted.iter().enumerate() {
        i.rolls[r] = crate::gear::roll_candidates(w).next().ok_or_else(|| format!("grid {}: no roll byte {r} gives {w:?}", grid.hash))?;
    }
    let target: Vec<(i8, i32)> = reported.iter().filter_map(|&(h, v)| Some((crate::gear::stat_index(h)? as i8, v))).collect();
    // the stats each roll byte weights, with the picks as they are
    let weighted = |i: &Instance, r: usize| -> Vec<i8> {
        let mut s: Vec<i8> = visited(i).flat_map(|v| v.stats.iter()).filter(|e| e.roll as usize == r && e.roll >= 0).map(|e| e.stat).collect();
        s.sort();
        s.dedup();
        s
    };
    let off = |i: &Instance, stats: &[i8]| -> i64 {
        stats.iter().map(|&s| target.iter().find(|t| t.0 == s).map_or(0, |t| (stat(i, s) - t.1).abs() as i64)).sum()
    };
    // a roll byte is chosen against the stats it weights; twice round, as two bytes can
    // weight the same stat
    for _ in 0..2 {
        for r in 0..8 {
            let stats = weighted(&i, r);
            if stats.is_empty() {
                continue;
            }
            let mut best = (off(&i, &stats), i.rolls[r]);
            for b in crate::gear::roll_candidates(&wanted[r]) {
                i.rolls[r] = b;
                let d = off(&i, &stats);
                if d < best.0 {
                    best = (d, b);
                }
            }
            i.rolls[r] = best.1;
        }
    }
    let mut missed: Vec<i8> = (0..8).flat_map(|r| weighted(&i, r)).filter(|&s| off(&i, &[s]) != 0).collect();
    missed.sort();
    missed.dedup();
    Ok((i.nodes, i.rolls, missed))
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::gear::{by_hash, grids, StatEntry};
    use std::collections::HashMap;

    #[test]
    fn curve_points() {
        // clamped to the ends, linear between two points
        let c = [(0, 3.0), (20, 100.0), (40, 200.0)];
        assert_eq!([at(&c, -5.0), at(&c, 0.0), at(&c, 10.0), at(&c, 30.0), at(&c, 40.0), at(&c, 99.0)], [3.0, 3.0, 51.5, 150.0, 200.0, 200.0]);
        assert_eq!(at(&[], 1.0), 0.0);
        // the stat table: Light (row 0) is 400 at level 60 and not split over the slots;
        // Intellect, Discipline and Strength (5 to 7) are 516 there and split over seven slots
        let t = curves();
        let light = t[0].as_ref().unwrap();
        assert_eq!((at(&light.ints, 60.0), light.split, at(&light.floats, 100.0)), (400.0, false, 10.0));
        for row in 5..8 {
            let c = t[row].as_ref().unwrap();
            assert_eq!((at(&c.ints, 60.0), c.split, c.shares.len(), c.shares.iter().map(|s| s.1 as i32).sum::<i32>()), (516.0, true, 7, 60), "{row}");
        }
    }

    #[test]
    fn grid_walk() {
        // a made-up grid on a real gauntlet (equipment slot row 2: 8 of the 60 parts): node 0
        // gives its only variant, node 1 the variant its roll byte picks, node 2 (a random
        // pick of three steps) only the picked step, node 3 is not activated
        let entry = |stat, fixed, min, max, roll| StatEntry { stat, fixed, min, max, roll };
        let gives = |list: &[((usize, usize), i16, &[StatEntry])]| list.iter().map(|&(k, bonus, stats)| (k, Variant { bonus, stats: stats.to_vec(), perks: vec![] })).collect::<HashMap<_, _>>();
        let node = |steps, roll, variants: &[i64], gives| GridNode { steps, roll, flags: 0, variants: variants.to_vec(), gives, costs: HashMap::new(), set: None, slots: HashMap::new(), options: HashMap::new(), auto: None };
        let grid = Grid {
            hash: 1,
            nodes: vec![
                node(1, None, &[1], gives(&[((0, 0), 0, &[entry(6, 0, 0.5, 1.0, 1), entry(9, 7, 2.0, 2.0, -1)])])),
                node(1, Some(0), &[3], gives(&[((0, 1), 0, &[entry(5, 0, 1.0, 1.0, -1)]), ((0, 2), 100, &[entry(5, 30, 1.0, 1.0, -1)])])),
                node(3, Some(2), &[1, 1, 1], gives(&[((0, 0), 0, &[entry(9, 100, 1.0, 1.0, -1)]), ((1, 0), 0, &[entry(9, 1000, 1.0, 1.0, -1)])])),
                node(1, None, &[1], gives(&[((0, 0), 50, &[entry(9, 5, 1.0, 1.0, -1)])])),
            ],
            choices: 0,
            rolls: vec![],
            progression: -1,
        };
        let item = by_hash(3055446327).unwrap();
        assert_eq!(item.equipment_row, Some(2));
        let mut nodes = [0u8; 36];
        nodes[..4].copy_from_slice(&[1, 1, 2, 0]);
        let mut i = Instance { item, grid: Some(&grid), level: 60, quality: 0, nodes, rolls: [1, 255, 0, 0, 0, 0, 0, 0] };
        // 516 * 8 / 60 = 68.8: Intellect whole, Discipline at the top of its range
        assert_eq!((bonus(&i), stat(&i, 5), stat(&i, 6), stat(&i, 9)), (0, 68, 68, 1014));
        // half way up the range, each term cut to a whole number
        i.rolls[1] = 51;
        assert_eq!(stat(&i, 6), (68.8f32 * 0.6) as i32);
        // (the roll byte is over 255: 153 of them is 0.6 of the range, weight 0.8, 55.04)
        i.rolls[1] = 153;
        assert_eq!(stat(&i, 6), 55);
        i.rolls[1] = 51;
        // the other variant: a fixed 30 and 100 quality, which is ten levels (level 40 is 300 on
        // the curve, 50 is 440)
        i.rolls[0] = 2;
        i.level = 40;
        assert_eq!((bonus(&i), stat(&i, 5), stat(&i, 6)), (100, 30, 35));
        i.level = 60;
        // a variant that gives nothing; the first step of the pick; no grid
        i.rolls[0] = 0;
        i.nodes[2] = 1;
        assert_eq!((stat(&i, 5), stat(&i, 9)), (0, 114));
        i.grid = None;
        assert_eq!(stat(&i, 9), 0);
    }

    #[test]
    fn dattowatto_stat_rolls() {
        let _store = crate::account::test_store();
        let dir = crate::bungie::tests::dattowatto("stats");
        let (a, _) = crate::bungie::import(&dir).unwrap();
        std::fs::remove_dir_all(dir.parent().unwrap().parent().unwrap()).unwrap();
        let (mut armour, mut rolled, mut primaries) = (0, 0, 0);
        for it in a.characters.iter().flat_map(|c| &c.items) {
            let (row, rep) = (by_hash(it.hash).unwrap(), it.reported.as_ref().unwrap());
            let Some(g) = row.talent_grid else { continue };
            let grid = &grids()[g as usize];
            let (nodes, rolls, missed) = solve(row, grid, rep.item_level, rep.quality_level, &rep.nodes, &rep.stats).unwrap();
            assert!(missed.is_empty(), "{} {missed:?}", it.hash);
            let i = Instance { item: row, grid: Some(grid), level: rep.item_level, quality: rep.quality_level, nodes, rolls };
            // the node bytes and the picks are those of the plain solution
            let (plain, _) = crate::gear::instance_bytes(grid, &rep.nodes).unwrap();
            assert_eq!(nodes, plain);
            // attack, defense or Light as Bungie.net gives it
            // (a vehicle's is its speed, another stat)
            if let Some(primary) = it.primary.filter(|_| row.equipment_row != Some(10)) {
                assert_eq!(stat(&i, 0), primary, "{}", it.hash);
                primaries += 1;
            }
            // Intellect, Discipline and Strength of every armour piece, ghost, class item and
            // artifact, as Bungie.net gives them
            let ids: Vec<(i8, i32)> = rep.stats.iter().filter_map(|&(h, v)| Some((crate::gear::stat_index(h)? as i8, v))).filter(|s| (5..8).contains(&s.0)).collect();
            if !ids.is_empty() {
                armour += 1;
                rolled += rolls[..2].iter().filter(|&&b| b != 0).count();
                for (s, v) in ids {
                    assert_eq!(stat(&i, s), v, "{} stat {s}", it.hash);
                }
            }
        }
        assert_eq!((armour, primaries), (21, 30));
        assert!(rolled > 30, "{rolled}");
    }
}
