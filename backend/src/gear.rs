//! Characters' equipped gear.
//!
//! Items are named by their client item index: the row in the inventory item map 80A5FFBE
//! (`items()`: analysis/ps4-0133/investment/items.tsv, generated from the packages by
//! tools/packages/item_table.py). A loadout (0x80801855, member 6
//! at +0x1E8) holds 20 equipped entries 0x8080183C {i64 item instance id, i16 item index,
//! ...}; the client caches each entry's gear (0x556C70 -> 0x5568C0) and skips index -1. The
//! peer character (family 0, 0x808017FD member 3) and the character summary (family 3,
//! 0x80801954 member 4) both carry one: that is what the game dresses a player in.

use crate::invest::Value;
use std::collections::HashMap;
use std::sync::OnceLock;

/// A row of the item table. Not every column is read by the families yet (level, tier and class
/// are there for the reward and import code to come).
#[derive(Clone, Default)]
#[allow(dead_code)]
pub struct Item {
    pub index: i64,
    /// item hash (the map row; Bungie.net's itemHash)
    pub hash: u32,
    /// display name and type, from Bungie's manifest for the same hash (the client's own text is in
    /// localized string banks nothing here decodes yet)
    pub name: Option<String>,
    pub r#type: Option<String>,
    /// equipment slot code (definition +0x88), for items that can be equipped (they have an equip
    /// block): 2 primary, 3 special, 4 heavy, 6 subclass, 7 helmet, 8 gauntlets, 9 chest, 10 legs,
    /// 11 class item, 12 ship, 13 sparrow, 14 ghost, 25 emblem, 27 shader, 28 emote, 30 horn
    pub slot: Option<u8>,
    pub level: u8,
    pub tier: Option<u8>,
    /// titan, hunter or warlock when the equip requirements name a class flag
    pub class: Option<String>,
    /// weapon sandbox pattern index (0x54C7F0 table), for weapons
    pub pattern: Option<i64>,
    /// investment stats from the definition: [stat index, value]
    pub stats: Vec<[i64; 2]>,
    /// default gear parts from the arrangement: [part key, gear index]
    pub gear: Vec<[i64; 2]>,
    /// the arrangement's base gear (its key -1 part)
    pub base: Option<i64>,
    /// the equip block's equipment slot row (definition +0x18 block, +0x18)
    pub equipment_row: Option<i64>,
    /// the equip block's requirement lists, as unlock expressions: the can-equip check
    /// (00269a50 -> 0028ea60) wants every one to hold
    pub requirements: Vec<Vec<crate::progression::UnlockOp>>,
    /// the item's talent grid: a row of `grids()` (the i16 behind definition +0x58)
    pub talent_grid: Option<i64>,
    /// the inventory bucket code (definition +0x88), equippable or not: which section of an
    /// inventory list the item goes in (inventory::buckets)
    pub bucket: u8,
    /// every unit is an instance of its own (definition +0x8b); otherwise units stack
    pub unique: bool,
    /// the most units one stack holds (definition +0x84)
    pub max_stack: i32,
}

/// A talent grid node: its steps, the roll byte it reads (the i8 behind node +0x28, when the
/// node has one), node +0x3c, and how many variants each step has.
#[derive(Clone, Debug, PartialEq)]
pub struct GridNode {
    pub steps: usize,
    pub roll: Option<i8>,
    pub flags: u32,
    pub variants: Vec<i64>,
    /// what a step's variant gives, by (step, variant), for those that give anything
    pub gives: HashMap<(usize, usize), Variant>,
    /// what activating a step costs, by step, for those that cost anything: requirement set
    /// indices (requirement_set), one, or one per material choice of the grid
    pub costs: HashMap<usize, Vec<u16>>,
    /// the node's exclusive set (node +0x38; None for 811c9dc5): of the nodes with the same
    /// value one at a time is active (00284ca0)
    pub set: Option<u32>,
    /// the slot entries of a step's variants, by (step, variant), for the grids whose entries
    /// name anything (grid_slots: what fills an item's ability slots)
    pub slots: HashMap<(usize, usize), Vec<crate::grid_slots::SlotEntry>>,
    /// what a step's variants change about the abilities, by (step, variant): (option hash, the ability's
    /// id or -1) (grid_slots::options)
    pub options: HashMap<(usize, usize), Vec<(u32, i8)>>,
    /// for a node that activates by itself (flags bits 0-2), what it needs (grid_init)
    pub auto: Option<crate::grid_init::Auto>,
}

/// A variant's level bonus (variant +0x48), stat entries and perk table rows (variant +0x20).
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Variant {
    pub bonus: i16,
    pub stats: Vec<StatEntry>,
    pub perks: Vec<u16>,
}

/// A stat entry of a variant: {i32 fixed value (0: the stat's curve), f32 minimum and maximum
/// weight, i8 stat table row, i8 roll byte index (-1: the minimum is the weight)}.
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct StatEntry {
    pub stat: i8,
    pub fixed: i32,
    pub min: f32,
    pub max: f32,
    pub roll: i8,
}

/// A row of the talent grid list (investment root +0x468): the index an instance names its
/// grid by (instance data +0x20; definitions manager vtable +0x4e0).
#[derive(Clone, Debug)]
pub struct Grid {
    pub hash: u32,
    pub nodes: Vec<GridNode>,
    /// how many material choices the grid has (grid byte +0x32): grid instance init (00283b20)
    /// picks one at random into the instance (instance data +0x4e, member 5)
    pub choices: u8,
    /// the largest value of each roll byte grid instance init rolls (grid +0x20, byte +4 of each row)
    pub rolls: Vec<u8>,
    /// the progression of the instance's own record (grid +0x30; -1 none)
    pub progression: i16,
}

/// analysis/ps4-0133/investment/talent_grids.tsv (tools/packages/talent_grids.py, from the 01.33 packages).
pub fn grids() -> &'static [Grid] {
    static T: OnceLock<Vec<Grid>> = OnceLock::new();
    T.get_or_init(|| {
        rows(include_str!("../../analysis/ps4-0133/investment/talent_grids.tsv"))
            .enumerate()
            .map(|(i, r)| {
                assert_eq!(r["index"].parse::<usize>().expect("index"), i, "talent_grids.tsv out of order");
                let nodes = r.get("nodes").copied().unwrap_or_default().split_whitespace().map(|n| {
                    let f: Vec<&str> = n.split(':').collect();
                    GridNode {
                        steps: f[0].parse().expect("steps"),
                        roll: (f[1] != "-").then(|| f[1].parse().expect("roll")),
                        flags: u32::from_str_radix(f[2], 16).expect("flags"),
                        variants: f[3].split('/').filter(|v| !v.is_empty()).map(|v| v.parse().expect("variants")).collect(),
                        gives: HashMap::new(),
                        costs: HashMap::new(),
                        set: f.get(4).filter(|&&x| x != "-").map(|x| u32::from_str_radix(x, 16).expect("set")),
                        slots: HashMap::new(),
                        options: HashMap::new(),
                        auto: None,
                    }
                });
                let mut nodes: Vec<GridNode> = nodes.collect();
                // `node.step.variant:bonus:stat,fixed,min,max,roll;...:perk/perk/...`
                for cell in r.get("stats").copied().unwrap_or_default().split_whitespace() {
                    let f: Vec<&str> = cell.split(':').collect();
                    let at: Vec<usize> = f[0].split('.').map(|x| x.parse().expect("place")).collect();
                    let stats = f[2].split(';').filter(|e| !e.is_empty()).map(|e| {
                        let v: Vec<&str> = e.split(',').collect();
                        StatEntry {
                            stat: v[0].parse().expect("stat"),
                            fixed: v[1].parse().expect("fixed"),
                            min: v[2].parse().expect("min"),
                            max: v[3].parse().expect("max"),
                            roll: v[4].parse().expect("roll"),
                        }
                    });
                    let perks = f.get(3).copied().unwrap_or_default().split('/').filter(|p| !p.is_empty()).map(|p| p.parse().expect("perk row"));
                    nodes[at[0]].gives.insert((at[1], at[2]), Variant { bonus: f[1].parse().expect("bonus"), stats: stats.collect(), perks: perks.collect() });
                }
                // `node.step:set/set/...`
                for cell in r.get("costs").copied().unwrap_or_default().split_whitespace() {
                    let (at, sets) = cell.split_once(':').expect("cost");
                    let (node, step) = at.split_once('.').expect("place");
                    let sets = sets.split('/').map(|x| x.parse().expect("requirement set")).collect();
                    nodes[node.parse::<usize>().expect("node")].costs.insert(step.parse().expect("step"), sets);
                }
                // `node.step.variant:id,slot,node,step,entry;...`
                for cell in r.get("slots").copied().unwrap_or_default().split_whitespace() {
                    let (at, entries) = cell.split_once(':').expect("slots");
                    let at: Vec<usize> = at.split('.').map(|x| x.parse().expect("place")).collect();
                    let entries = entries.split(';').map(|e| {
                        let v: Vec<i8> = e.split(',').map(|x| x.parse().expect("slot entry")).collect();
                        crate::grid_slots::SlotEntry { id: v[0], slot: v[1], refers: [v[2], v[3], v[4]] }
                    });
                    nodes[at[0]].slots.insert((at[1], at[2]), entries.collect());
                }
                // `node.step.variant:option,ability;...`
                for cell in r.get("options").copied().unwrap_or_default().split_whitespace() {
                    let (at, options) = cell.split_once(':').expect("options");
                    let at: Vec<usize> = at.split('.').map(|x| x.parse().expect("place")).collect();
                    let options = options.split(';').map(|o| {
                        let (hash, ability) = o.split_once(',').expect("option");
                        (u32::from_str_radix(hash, 16).expect("option hash"), ability.parse().expect("ability"))
                    });
                    nodes[at[0]].options.insert((at[1], at[2]), options.collect());
                }
                // `node:levels:lists:block`
                for cell in r.get("activation").copied().unwrap_or_default().split_whitespace() {
                    let f: Vec<&str> = cell.split(':').collect();
                    let node: usize = f[0].parse().expect("node");
                    let levels: Vec<u8> = f[1].split('/').filter(|x| !x.is_empty()).map(|x| x.parse().expect("level")).collect();
                    let lists = if levels.is_empty() { vec![] } else { f[2].split('/').map(crate::grid_init::unlock_list).collect() };
                    let block = (f[3] != "-").then(|| {
                        let (level, list) = f[3].split_once('@').expect("block");
                        (level.parse().expect("block level"), crate::grid_init::unlock_list(list))
                    });
                    nodes[node].auto = Some(crate::grid_init::Auto { levels, lists, block });
                }
                let choices = r.get("choices").map_or(0, |c| c.parse().expect("choices"));
                let rolls = r.get("rolls").copied().unwrap_or_default().split('/').filter(|x| !x.is_empty()).map(|x| x.parse().expect("roll")).collect();
                let progression = r.get("progression").map_or(-1, |c| c.parse().expect("progression"));
                Grid { hash: r["hash"].parse().expect("hash"), nodes, choices, rolls, progression }
            })
            .collect()
    })
}

/// One entry of a requirement set: an item table row, how many, and the entry's flags (1: the
/// item is taken; 0x100: the item is not listed as a requirement, which Glimmer's entries carry).
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Cost {
    pub item: i64,
    pub count: i32,
    pub flags: u16,
}

/// A row of the requirement set table (investment root +0x458, definitions manager vtable
/// +0x4e8 via +0x2e8; checked by 00271d30): 16-byte rows {u32 hash, u32, i64 offset relative to
/// itself to a TagArray of 12-byte entries {u16 item row, u16, i32 count, u16 flags}}.
pub fn requirement_set(index: u16) -> Vec<Cost> {
    let b = crate::progression::tag(0x458);
    let (n, start) = crate::progression::tag_array(b, 8);
    if index as i64 >= n {
        return vec![];
    }
    let row = start + 0x10 * index as usize + 8;
    let (n, start) = crate::progression::tag_array(b, (row as i64 + crate::progression::i64_at(b, row)) as usize);
    (0..n.max(0) as usize)
        .map(|e| {
            let at = start + 12 * e;
            Cost {
                item: u16::from_le_bytes([b[at], b[at + 1]]) as i64,
                count: i32::from_le_bytes(b[at + 4..at + 8].try_into().unwrap()),
                flags: u16::from_le_bytes([b[at + 8], b[at + 9]]),
            }
        })
        .collect()
}

/// The grid's material choice (instance data +0x4e, member 5) that makes its nodes cost what
/// Bungie.net reports: (node, [(material item hash, count)]) per node that still costs anything.
/// A step with one requirement set costs it whatever the choice (00285190); one with a set per
/// choice costs the set the choice names. When nothing reported tells the choices apart (no
/// node left to pay for, or one whose step has a single set), the choice cannot be seen in the
/// game and 0 is served.
pub fn material_choice(grid: &Grid, materials: &[(usize, Vec<(u32, i32)>)]) -> Result<u8, String> {
    let wanted = |m: &[(u32, i32)]| {
        let mut m = m.to_vec();
        m.sort_unstable();
        m
    };
    let paid = |set: u16| {
        let mut m: Vec<(u32, i32)> = requirement_set(set)
            .iter()
            .map(|c| (items().get(c.item as usize).map_or(0, |i| i.hash), c.count))
            .collect();
        m.sort_unstable();
        m
    };
    let mut candidates: Vec<u8> = (0..grid.choices.max(1)).collect();
    for (node, mats) in materials.iter().filter(|(_, m)| !m.is_empty()) {
        let def = grid.nodes.get(*node).ok_or_else(|| format!("grid {}: no node {node}", grid.hash))?;
        let want = wanted(mats);
        // the step paying is not named: any of the node's steps that costs this will do
        if def.costs.values().any(|sets| sets.len() == 1 && paid(sets[0]) == want) {
            continue;
        }
        let fits: Vec<u8> = def.costs.values()
            .filter(|sets| sets.len() > 1)
            .flat_map(|sets| sets.iter().enumerate().filter(|&(_, &s)| paid(s) == want).map(|(k, _)| k as u8))
            .collect();
        candidates.retain(|k| fits.contains(k));
        if candidates.is_empty() {
            return Err(format!("grid {}: no material choice makes node {node} cost {mats:?}", grid.hash));
        }
    }
    Ok(candidates[0])
}

/// An instance's node bytes (instance data +0x22, 36) and roll bytes (+0x46, 8) for the node
/// states Bungie.net reports: (activated, step index) per node, in grid order.
///
/// What the client does with them (talent_grid_auto_activate 00283da0, 00286770):
/// - a node byte is the number of the node's steps that are activated;
/// - a node with one step and a roll byte shows variant `roll byte % variants` of that step
///   (Bungie.net's step index of such a node is that variant: 137 nodes of the saved account
///   have one within the step's variant count, none beyond it);
/// - a node with several steps and a roll pointer is a random pick: its byte is the picked
///   step + 1 (0: not picked yet, the client picks when the node activates; with a roll byte
///   index other than -1 the pick is `roll byte % steps`).
/// A node with several steps and no roll pointer advances step by step; none of the saved
/// account's items has one, so its byte (steps passed, plus one when activated) is inferred.
pub fn instance_bytes(grid: &Grid, nodes: &[(bool, i32, i32)]) -> Result<([u8; 36], [u8; 8]), String> {
    let (bytes, wanted) = node_bytes(grid, nodes)?;
    let mut rolls = [0u8; 8];
    for (r, w) in wanted.iter().enumerate() {
        rolls[r] = roll_candidates(w).next().ok_or_else(|| format!("grid {}: no roll byte {r} gives {w:?}", grid.hash))?;
    }
    Ok((bytes, rolls))
}

/// The node states (activated, step index, state 0) of an instance's node and roll bytes: the
/// inverse of node_bytes. A node picked at random that is not active yet shows the step its roll
/// byte gives (step 0 without one).
pub fn node_states(grid: &Grid, bytes: &[u8; 36], rolls: &[u8; 8]) -> Vec<(bool, i32, i32)> {
    grid.nodes
        .iter()
        .zip(bytes)
        .map(|(def, &b)| {
            let roll = def.roll.filter(|&r| r >= 0).map(|r| rolls[r as usize & 7] as i32);
            let step = if def.steps <= 1 {
                let variants = def.variants.first().copied().unwrap_or(1).max(1) as i32;
                roll.filter(|_| variants > 1).map_or(0, |r| r % variants)
            } else if b > 0 {
                b as i32 - 1
            } else if def.roll.is_some() {
                roll.map_or(0, |r| r % def.steps as i32)
            } else {
                0
            };
            (b > 0, step, 0)
        })
        .collect()
}

/// Give an item the backend makes a new talent grid instance (grid_init::new_instance, the
/// client's 00283b20) for a character with unlock state `unlocks`: its record on the grid's
/// progression at 0, and the node states, rolls, material choice and ability slots init makes.
/// The generator is seeded from the instance id (what Bungie's servers seed it with is not
/// known). An item without a grid is left as it is.
pub fn make_instance(item: &mut crate::account::Item, unlocks: &dyn crate::progression::UnlockState) -> Result<(), String> {
    make_instance_at(item, unlocks, 0, 0)
}

/// make_instance for an item that comes at a level (0: the definition's own) and, when `required` is given (above 0),
/// needs that character level instead of the one the definition's rule says: 0026e3d0, which the client also makes a
/// vendor's preview with.
pub fn make_instance_at(item: &mut crate::account::Item, unlocks: &dyn crate::progression::UnlockState, level: i32, required: i32) -> Result<(), String> {
    let row = by_hash(item.hash).ok_or_else(|| format!("item {} is not in the client's item table", item.hash))?;
    make_grid_instance(item, row, unlocks)?;
    if let Some(l) = item_level(row.index) {
        let level = if level > 0 { level } else { l.level };
        let instance = item.reported.get_or_insert_default();
        (instance.item_level, instance.quality_level) = (level, l.quality);
        instance.equip_level = if required > 0 { required } else { l.required(level) };
    }
    Ok(())
}

/// What an item's level is made from (item_levels.tsv; definition +0x30).
#[derive(Clone, Copy, Debug, PartialEq)]
struct ItemLevel {
    level: i32,
    quality: i32,
    step: i32,
    add: i32,
    most: i32,
    fixed: i32,
}

impl ItemLevel {
    /// The character level an item of `level` needs (00270820).
    fn required(&self, level: i32) -> i32 {
        if self.fixed > 0 {
            return self.fixed;
        }
        let from = if self.step > 0 { level - level % self.step } else { 0 } + self.add;
        if self.most > 0 { from.min(self.most) } else { from }
    }
}

fn item_level(index: i64) -> Option<ItemLevel> {
    static T: OnceLock<Vec<(i64, i64, ItemLevel)>> = OnceLock::new();
    let runs = T.get_or_init(|| {
        rows(include_str!("../../analysis/ps4-0133/investment/item_levels.tsv")).map(|r| {
            let n = |c: &str| r[c].parse::<i32>().expect("a number");
            (n("first").into(), n("last").into(),
             ItemLevel { level: n("level"), quality: n("quality"), step: n("step"), add: n("add"), most: n("most"), fixed: n("fixed") })
        }).collect()
    });
    runs.iter().find(|r| (r.0..=r.1).contains(&index)).map(|r| r.2)
}

fn make_grid_instance(item: &mut crate::account::Item, row: &Item, unlocks: &dyn crate::progression::UnlockState) -> Result<(), String> {
    let Some(g) = row.talent_grid else { return Ok(()) };
    let grid = grids().get(g as usize).ok_or_else(|| format!("item {}: no grid {g}", item.hash))?;
    let mut rng = item.id as u32 ^ (item.id >> 32) as u32;
    let made = crate::grid_init::new_instance(grid, &mut rng, Some(unlocks))?;
    item.record = Some(crate::progression::Record { total: 0, accumulator_a: 0, accumulator_b: 0, progression: grid.progression });
    item.reported = Some(crate::account::Reported {
        talent_grid: grid.hash,
        nodes: node_states(grid, &made.nodes, &made.rolls),
        rolls: Some(made.rolls),
        slots: Some(made.slots),
        choice: Some(made.choice),
        ..Default::default()
    });
    Ok(())
}

/// A node's byte (instance data +0x22) for its state as stored: (activated, step index).
/// The inverse of what node_bytes writes.
fn node_byte(def: &GridNode, (activated, step): (bool, i32)) -> i64 {
    if def.steps > 1 && def.roll.is_none() { step as i64 + activated as i64 } else { activated as i64 }
}

/// The state for a node byte, keeping the step a roll gives.
fn node_state(def: &GridNode, byte: i64, step: i32) -> (bool, i32) {
    if def.steps > 1 && def.roll.is_none() { (byte > 0, (byte - 1).max(0) as i32) } else { (byte > 0, step) }
}

/// The node of `n`'s exclusive set that is active, other than `n` (00284ca0: the first in grid
/// order whose byte is not 0).
fn active_in_set(grid: &Grid, nodes: &[(bool, i32, i32)], n: usize) -> Option<usize> {
    let set = grid.nodes[n].set?;
    (0..grid.nodes.len()).find(|&i| i != n && grid.nodes[i].set == Some(set) && node_byte(&grid.nodes[i], (nodes[i].0, nodes[i].1)) != 0)
}

/// Talent grid request 0x321 {item id, node}: activate a node. What the client checks before it
/// sends (00284e10) is checked again: the node exists, it does not activate by an unlock (flags
/// bit 2), no other node of its exclusive set is active, and it has a step left (a node picked
/// at random is activated once; one that advances step by step takes one step a request; a
/// node with one step once). The server's own rules are not in the client: what activating
/// does is inferred from these checks (the byte goes up by one), and the level a step needs
/// (00285050) and what it costs (00285190) are left to the client, as the backend keeps no
/// currencies or materials.
pub fn activate_node(grid: &Grid, nodes: &mut [(bool, i32, i32)], n: usize) -> Result<(), String> {
    let def = grid.nodes.get(n).filter(|_| n < nodes.len()).ok_or_else(|| format!("grid {}: no node {n}", grid.hash))?;
    if def.flags & 4 != 0 {
        return Err(format!("grid {} node {n} activates by an unlock", grid.hash));
    }
    if let Some(other) = active_in_set(grid, nodes, n) {
        return Err(format!("grid {} node {n}: node {other} of its set is active", grid.hash));
    }
    let byte = node_byte(def, (nodes[n].0, nodes[n].1));
    let last = if def.steps > 1 && def.roll.is_none() { def.steps as i64 } else { 1 };
    if byte >= last {
        return Err(format!("grid {} node {n} is fully activated", grid.hash));
    }
    let (activated, step) = node_state(def, byte + 1, nodes[n].1);
    nodes[n].0 = activated;
    nodes[n].1 = step;
    Ok(())
}

/// Talent grid request 0x322 {item id, node}: make a node the active one of its exclusive set.
/// As the client checks it (00286130): the node has a set and another node of it is active; the
/// node then has that node's byte, at most its own number of steps, and the other none
/// (inferred, as for activate_node).
pub fn swap_node(grid: &Grid, nodes: &mut [(bool, i32, i32)], n: usize) -> Result<(), String> {
    let def = grid.nodes.get(n).filter(|_| n < nodes.len()).ok_or_else(|| format!("grid {}: no node {n}", grid.hash))?;
    let other = active_in_set(grid, nodes, n).ok_or_else(|| format!("grid {} node {n}: no other node of its set is active", grid.hash))?;
    let odef = &grid.nodes[other];
    let byte = node_byte(odef, (nodes[other].0, nodes[other].1)).min(def.steps.max(1) as i64);
    let (activated, step) = node_state(def, byte, nodes[n].1);
    nodes[n].0 = activated;
    nodes[n].1 = step;
    let (activated, step) = node_state(odef, 0, nodes[other].1);
    nodes[other].0 = activated;
    nodes[other].1 = step;
    Ok(())
}

/// An instance's node and roll bytes for what is stored of it: the node states with the rolls
/// kept since they changed, or solved from the stats Bungie.net reported.
pub fn instance_of(row: &Item, grid: &Grid, rep: &crate::account::Reported) -> Result<([u8; 36], [u8; 8]), String> {
    match rep.rolls {
        Some(rolls) => {
            let (nodes, wanted) = node_bytes(grid, &rep.nodes)?;
            match wanted.iter().enumerate().find(|(r, w)| !w.iter().all(|&(m, v)| rolls[*r] as i64 % m == v)) {
                Some((r, _)) => Err(format!("grid {}: roll byte {r} no longer gives the nodes their variants", grid.hash)),
                None => Ok((nodes, rolls)),
            }
        }
        None => crate::item_stats::solve(row, grid, rep.item_level, rep.quality_level, &rep.nodes, &rep.stats).map(|(n, r, _)| (n, r)),
    }
}

/// Talent grid requests from the item screens (sent by 00a43860): 0x321 {item id, node}
/// activates a node (activate_node), 0x322 {item id, node} makes it the active one of its set
/// (swap_node). The item's rolls are kept as they were.
pub fn grid_request(item: &mut crate::account::Item, request: u16, node: usize) -> Result<(), String> {
    let row = by_hash(item.hash).ok_or_else(|| format!("item {} is not in the client's item table", item.hash))?;
    let grid = row.talent_grid.and_then(|g| grids().get(g as usize)).ok_or_else(|| format!("item {} has no talent grid", item.hash))?;
    let rep = item.reported.as_mut().ok_or_else(|| format!("item {} has no node states", item.id))?;
    let (_, rolls) = instance_of(row, grid, rep)?;
    let mut nodes = rep.nodes.clone();
    match request {
        0x321 => activate_node(grid, &mut nodes, node)?,
        0x322 => swap_node(grid, &mut nodes, node)?,
        r => return Err(format!("request {r:#x} is not a talent grid request the backend handles")),
    }
    // the perks of the variants the change turns off and on, of those the game simulates (the
    // only ones the loadout lists hold): Bungie.net's list is kept for the rest (it is what the
    // item was reported with; it shows fewer perks than the grid has, and the grid alone does
    // not give it)
    let instance = |nodes| crate::item_stats::Instance { item: row, grid: Some(grid), level: rep.item_level, quality: rep.quality_level, nodes, rolls };
    let before = crate::item_stats::variant_perks(&instance(node_bytes(grid, &rep.nodes)?.0));
    let after = crate::item_stats::variant_perks(&instance(node_bytes(grid, &nodes)?.0));
    let hashes = |rows: &[u16], other: &[u16]| {
        rows.iter().filter(|r| !other.contains(r)).filter_map(|&r| perk_hash(r)).filter(|&h| perk_index(h).is_some()).collect::<Vec<u32>>()
    };
    let (off, on) = (hashes(&before, &after), hashes(&after, &before));
    rep.perks.retain(|p| !off.contains(&p.0));
    for h in on {
        if !rep.perks.iter().any(|p| p.0 == h) {
            rep.perks.push((h, true));
        }
    }
    // the ability slots keep their places across the change (grid_slots)
    if grid.nodes.iter().any(|n| !n.slots.is_empty()) {
        let had = ability_slots(grid, &node_bytes(grid, &rep.nodes)?.0, &rolls, rep.slots)?;
        rep.slots = Some(crate::grid_slots::slots(grid, &node_bytes(grid, &nodes)?.0, &rolls, had)?);
    }
    rep.nodes = nodes;
    rep.rolls = Some(rolls);
    Ok(())
}

/// An instance's ability slots (instance member 1, grid_slots), from the slots kept since its
/// nodes last changed (None: all empty, as an instance starts).
pub fn ability_slots(grid: &Grid, nodes: &[u8; 36], rolls: &[u8; 8], had: Option<[crate::grid_slots::Place; 5]>)
    -> Result<[crate::grid_slots::Place; 5], String> {
    crate::grid_slots::slots(grid, nodes, rolls, had.unwrap_or([crate::grid_slots::EMPTY; 5]))
}

/// The roll bytes that give every node reading the byte its variant: (modulus, residue) each.
pub fn roll_candidates(wanted: &[(i64, i64)]) -> impl Iterator<Item = u8> + '_ {
    (0..=255u8).filter(move |&b| wanted.iter().all(|&(m, v)| b as i64 % m == v))
}

/// The node bytes, and per roll byte what the nodes need of it: (modulus, residue) each.
pub fn node_bytes(grid: &Grid, nodes: &[(bool, i32, i32)]) -> Result<([u8; 36], [Vec<(i64, i64)>; 8]), String> {
    if nodes.len() != grid.nodes.len() || nodes.len() > 36 {
        return Err(format!("grid {} has {} nodes, the instance {}", grid.hash, grid.nodes.len(), nodes.len()));
    }
    let mut bytes = [0u8; 36];
    // per roll byte: (modulus, residue) it must satisfy
    let mut wanted: [Vec<(i64, i64)>; 8] = Default::default();
    for (i, (def, &(activated, step, _))) in grid.nodes.iter().zip(nodes).enumerate() {
        let step = step as i64;
        let roll = def.roll.filter(|&r| r >= 0).map(|r| r as usize);
        if roll.is_some_and(|r| r >= 8) {
            return Err(format!("grid {} node {i}: roll byte {:?}", grid.hash, def.roll));
        }
        if def.steps <= 1 {
            let variants = def.variants.first().copied().unwrap_or(1).max(1);
            match roll {
                Some(r) if variants > 1 => {
                    if step >= variants {
                        return Err(format!("grid {} node {i}: variant {step} of {variants}", grid.hash));
                    }
                    wanted[r].push((variants, step));
                }
                _ if step != 0 => return Err(format!("grid {} node {i}: step {step} of a node with one", grid.hash)),
                _ => {}
            }
            bytes[i] = activated as u8;
        } else {
            if step >= def.steps as i64 {
                return Err(format!("grid {} node {i}: step {step} of {}", grid.hash, def.steps));
            }
            if def.roll.is_some() {
                if let Some(r) = roll {
                    wanted[r].push((def.steps as i64, step));
                }
                bytes[i] = if activated { step as u8 + 1 } else { 0 };
            } else {
                bytes[i] = step as u8 + activated as u8;
            }
        }
    }
    Ok((bytes, wanted))
}

/// analysis/ps4-0133/investment/items.tsv (tools/packages/item_table.py, from the 01.33 packages), with names
/// joined from analysis/bungie-manifest/items.tsv.
pub fn items() -> &'static [Item] {
    static T: OnceLock<Vec<Item>> = OnceLock::new();
    T.get_or_init(|| parse_items(include_str!("../../analysis/ps4-0133/investment/items.tsv"),
                                 include_str!("../../analysis/bungie-manifest/items.tsv")))
}

fn rows(text: &str) -> impl Iterator<Item = HashMap<&str, &str>> {
    let mut lines = text.lines().filter(|l| !l.starts_with('#'));
    let header: Vec<&str> = lines.next().unwrap_or_default().split('\t').collect();
    lines.map(move |l| header.iter().copied().zip(l.split('\t')).collect())
}

fn pairs(cell: &str) -> Vec<[i64; 2]> {
    cell.split(',')
        .filter(|p| !p.is_empty())
        .map(|p| {
            let (a, b) = p.split_once(':').expect("pair");
            [a.parse().expect("int"), b.parse().expect("int")]
        })
        .collect()
}

fn parse_items(table: &str, manifest: &str) -> Vec<Item> {
    let names: HashMap<u32, (String, String)> = rows(manifest)
        .map(|r| (r["hash"].parse().expect("hash"), (r["name"].to_string(), r["type_name"].to_string())))
        .collect();
    let opt = |s: &str| (!s.is_empty()).then(|| s.parse::<i64>().expect("int"));
    rows(table)
        .enumerate()
        .map(|(i, r)| {
            let index: i64 = r["index"].parse().expect("index");
            assert_eq!(index, i as i64, "items.tsv out of order");
            let hash: u32 = r["hash"].parse().expect("hash");
            let equippable = opt(r["equipment_row"]).is_some_and(|row| row >= 0);
            let (name, ty) = names.get(&hash).cloned().unwrap_or_default();
            Item {
                index,
                hash,
                name: (!name.is_empty()).then_some(name),
                r#type: (!ty.is_empty()).then_some(ty),
                slot: equippable.then(|| r["slot"].parse().expect("slot")),
                level: r["level"].parse().expect("level"),
                tier: Some(r["tier"].parse().expect("tier")),
                class: (!r["class"].is_empty()).then(|| r["class"].to_string()),
                pattern: opt(r["pattern"]).filter(|&p| p >= 0),
                stats: pairs(r["stats"]),
                gear: pairs(r["gear"]),
                base: opt(r["base"]),
                equipment_row: opt(r["equipment_row"]),
                requirements: r.get("requirements").copied().unwrap_or_default().split(';').filter(|e| !e.is_empty()).map(|e| {
                    e.split(',').map(|op| {
                        let (code, operand) = op.split_once(':').expect("instruction");
                        crate::progression::UnlockOp { opcode: code.parse().expect("opcode"), operand: operand.parse().expect("operand") }
                    }).collect()
                }).collect(),
                talent_grid: r.get("talent_grid").and_then(|g| opt(g)).filter(|&g| g >= 0),
                bucket: r["slot"].parse().expect("slot"),
                unique: r["unique"] == "1",
                max_stack: r["max_stack"].parse().expect("max_stack"),
            }
        })
        .collect()
}

/// The item table row of an item hash.
pub fn by_hash(hash: u32) -> Option<&'static Item> {
    static M: OnceLock<HashMap<u32, usize>> = OnceLock::new();
    let m = M.get_or_init(|| items().iter().enumerate().map(|(i, it)| (it.hash, i)).collect());
    m.get(&hash).map(|&i| &items()[i])
}

/// The row of a stat hash in the stat table (investment root +0x448: 16-byte rows {u32 hash, ...};
/// row 0 is Light, which is definitions globals +0x140).
pub fn stat_index(hash: u32) -> Option<i64> {
    let b = crate::progression::tag(0x448);
    let (n, s) = crate::progression::tag_array(b, 8);
    (0..n.max(0) as usize).position(|i| crate::progression::u32_at(b, s + 16 * i) == hash).map(|i| i as i64)
}

/// The row of a perk hash in the perk table (investment root +0x4d8: 8-byte rows {u32 hash,
/// i16, u16 has a sandbox perk}), for the perks the game simulates. The loadout's perk lists
/// hold these rows: the client (0x910C60, 0x912240) looks each up with 0x54C9B0 in a table of
/// the sandbox root (tag 80a5ffaa: one 16-byte row per row here, a sandbox perk hash or none
/// in each; the 641 rows with a hash there are the 641 rows flagged here).
pub fn perk_index(hash: u32) -> Option<i64> {
    let b = crate::progression::tag(0x4d8);
    let (n, s) = crate::progression::tag_array(b, 8);
    (0..n.max(0) as usize)
        .position(|i| crate::progression::u32_at(b, s + 8 * i) == hash)
        .filter(|&i| u16::from_le_bytes([b[s + 8 * i + 6], b[s + 8 * i + 7]]) != 0)
        .map(|i| i as i64)
}

/// Does the game simulate a timer's effect? The timers' table (investment root +0x118, second list: 8-byte rows {u32 hash, i16
/// perk}) names a row of the perk table, with its flag at +6. 1 to 3 are the ammo of the three syntheses.
pub fn timer_is_simulated(timer: usize) -> bool {
    use crate::progression::{i16_at, tag, tag_array};
    let b = tag(0x118);
    let (n, s) = tag_array(b, 0x18);
    if timer as i64 >= n {
        return false;
    }
    let perk = i16_at(b, s + 8 * timer + 4);
    let b = tag(0x4d8);
    let (n, s) = tag_array(b, 8);
    (0..n).contains(&(perk as i64)) && i16_at(b, s + 8 * perk as usize + 6) != 0
}

/// Loadout member 7 (+0x6E8, 0x808045AD: 8 x {i8 timer, i64 until}): the effects of used items that run at `now`, as 00288500
/// lists them. The game takes them from here: the timers of the active character alone only show in the menus.
pub fn effects_value(timers: &std::collections::BTreeMap<usize, i64>, now: i64) -> Value {
    use Value::*;
    let mut list: Vec<Option<Value>> = timers.iter().filter(|&(&t, &until)| until > now && timer_is_simulated(t)).take(8)
        .map(|(&t, &until)| Some(Struct(vec![Some(Int(t as i64)), Some(Int(until))]))).collect();
    list.resize(8, Some(Struct(vec![Some(Int(-1)), Some(Int(0))])));
    Array(list)
}

/// The hash of a perk table row.
pub fn perk_hash(row: u16) -> Option<u32> {
    let b = crate::progression::tag(0x4d8);
    let (n, s) = crate::progression::tag_array(b, 8);
    ((row as i64) < n).then(|| crate::progression::u32_at(b, s + 8 * row as usize))
}

/// The rows of the active perks of the equipped items a filter takes, as a loadout perk list
/// of `len` entries (-1 = unused).
fn perk_list(items: &[crate::account::Item], len: usize, take: impl Fn(&Item) -> bool) -> Value {
    let mut list: Vec<Option<Value>> = equipped(items)
        .filter(|(_, row)| take(row))
        .flat_map(|(inst, _)| inst.reported.iter().flat_map(|r| r.perks.iter()))
        .filter(|p| p.1)
        .filter_map(|p| perk_index(p.0))
        .take(len)
        .map(|i| Some(Value::Int(i)))
        .collect();
    list.resize(len, Some(Value::Int(-1)));
    Value::Array(list)
}

/// The subclass a new character of a class starts with: Striker, Gunslinger, Voidwalker (by
/// class value 0, 1, 2). The item data cannot single them out (the Taken King subclasses also
/// require only the class flag; the second subclasses add flag 2480), so they are named here:
/// each class began Destiny in this subclass. What else the original servers granted at creation
/// is server data the client does not hold; everything else comes from play
/// (docs/backend-accounts.md).
pub const STARTING_SUBCLASSES: [u32; 3] = [2455559914, 1716862031, 3828867689];

pub fn starting_subclass(class: i64) -> u32 {
    STARTING_SUBCLASSES[class.clamp(0, 2) as usize]
}

/// What a new character of a class (0 Titan, 1 Hunter, 2 Warlock) wears besides its subclass: helmet, gauntlets, chest,
/// legs, class item, Ghost and emblem. The Warlock's is what the live servers granted at a creation, in a capture D1
/// Reimagined read; the client's own default gear list (00576150) has each class's, in pairs of the same name, and the
/// other two are its same half of the pairs. Without armour the client draws no body: a head, boots and a rifle.
pub const STARTING_GEAR: [[u32; 7]; 3] = [
    [1503445621, 179288772, 2310156732, 2109934830, 4062024497, 2751204699, 1723894001], // Lightmail, Mark of the Risen
    [1302458343, 3544127854, 271923586, 1332238696, 3790886867, 2751204699, 855333071], // Prototype 0.9, Makeshift Scarf
    [532325552, 330109185, 2489524183, 1824954739, 322876326, 2751204699, 776529032],    // Born Spark, Potential Bond
];

/// Is any armour worn (every character wears some from its creation on: it only changes for other armour)?
pub fn wears_armour(items: &[crate::account::Item]) -> bool {
    equipped(items).any(|(_, r)| matches!(r.slot, Some(7..=11)))
}

/// The equipped items of a character, with their table rows (items whose hash the table
/// does not know are skipped).
fn equipped(items: &[crate::account::Item]) -> impl Iterator<Item = (&crate::account::Item, &'static Item)> {
    items.iter().filter(|i| i.equipped).filter_map(|i| by_hash(i.hash).map(|row| (i, row)))
}

/// The equipped subclass's five abilities (their ids, -1: none) with up to 16 options each, and up to 32 options
/// that are the character's own: what the character build (00288500) works out from the worn items' talent grids.
/// The game never runs that for the player it spawns; it takes the loadout's word (members 4 and 5).
type Abilities = ([(i8, Vec<u32>); 5], Vec<u32>);

pub fn abilities(items: &[crate::account::Item]) -> Abilities {
    let mut worn: Vec<(usize, &Grid, [u8; 36], [u8; 8], Option<[crate::grid_slots::Place; 5]>)> = equipped(items)
        .filter_map(|(inst, row)| {
            let slot = EQUIPMENT_SLOTS.iter().position(|s| row.slot == Some(*s))?;
            let grid = grids().get(row.talent_grid? as usize)?;
            let rep = inst.reported.as_ref()?;
            let (nodes, rolls) = instance_of(row, grid, rep).ok()?;
            Some((slot, grid, nodes, rolls, rep.slots))
        })
        .collect();
    worn.sort_by_key(|w| w.0);
    let mut ids = [-1i8; 5];
    // (the subclass is the first equipment slot)
    if let Some((_, grid, nodes, rolls, had)) = worn.iter().find(|w| w.0 == 0) {
        match ability_slots(grid, nodes, rolls, *had) {
            Ok(slots) => ids = crate::grid_slots::ids(grid, rolls, &slots),
            Err(e) => tracing::warn!("the equipped subclass has no abilities: {e}"),
        }
    }
    let mut each = ids.map(|id| (id, Vec::new()));
    let mut own = Vec::new();
    for (_, grid, nodes, rolls, _) in &worn {
        for (option, ability) in crate::grid_slots::options(grid, nodes, rolls).unwrap_or_default() {
            if ability == -1 {
                own.push(option);
                continue;
            }
            for (_, options) in each.iter_mut().filter(|(id, _)| *id == ability) {
                options.push(option);
            }
        }
    }
    each.iter_mut().for_each(|(_, o)| o.truncate(16));
    own.truncate(32);
    (each, own)
}

/// The emblem worn (equipment slot code 25), by item table row; -1 for none.
pub fn emblem(items: &[crate::account::Item]) -> i64 {
    equipped(items).into_iter().find(|(_, row)| row.slot == Some(25)).map_or(-1, |(_, row)| row.index)
}

/// A loadout value (0x80801855) with the character's equipped items, in equipment slot order;
/// each entry names its inventory item by instance id (item_values).
pub fn loadout_value(items: &[crate::account::Item], level: i64, stats: &[(i8, i32)]) -> Value {
    use Value::*;
    // entry p is equipment slot p (EQUIPMENT_SLOTS): the player configuration (0x912240)
    // reads the subclass, weapons, ... at fixed entries
    let mut slot: Vec<Option<(i64, &Item)>> = vec![None; 20];
    for (inst, row) in equipped(items) {
        if let Some(p) = row.slot.and_then(|code| EQUIPMENT_SLOTS.iter().position(|&s| s == code)) {
            slot[p] = Some((inst.id, row));
        }
    }
    let entries: Vec<Option<Value>> = slot
        .into_iter()
        // {i64 instance, i16 item index @8, i16 weapon sandbox pattern index @0xA (0x910C60 takes
        // the weapon's gear from the 0x54C7F0 pattern table; 0 elsewhere), i16 base gear @0xC}
        .map(|e| {
            let (id, index) = e.map_or((0, -1), |(id, it)| (id, it.index));
            let item = e.map(|(_, it)| it);
            // (an empty entry names none: record 0 is the Ghost, which an unarmed Guardian then held as a weapon: B0367)
            let pattern = item.map_or(-1, |it| it.pattern.unwrap_or(0));
            // member 3 (@0xC): the item's base gear index (0x54C5B0 table: the definition
            // arrangement's base). 0x54DFF0 resolves its parts (weapon / armor models) from it into
            // the player's per-slot part handles (player record +0x9C8); member 4 (@0xE, 7 x
            // i16) would override single parts with other indices of the same table
            let base = item.and_then(|it| it.base).unwrap_or(0);
            let mut e = vec![Some(Int(id)), Some(Int(index)), Some(Int(pattern)), Some(Int(base)), None, None, None];
            // member 6 (@0x28, 0x808046BC): the gear parts {i8 key, i16 gear index}; the
            // weapon config (0x9109B0) looks up parts 5-7 here for the weapon's gear request
            if let Some(it) = item.filter(|it| !it.gear.is_empty()) {
                let parts: &[[i64; 2]] = &it.gear;
                e[6] = Some(Array(parts.iter().take(6).map(|[k, g]| Some(Struct(vec![Some(Int(*k)), Some(Int(*g))]))).collect()));
            }
            Some(Struct(e))
        })
        .collect();
    let mut m = vec![None; 16];
    // member 0 (i32): the character's level, as the character screen's list shows it (checked
    // on screen with a distinct value)
    m[0] = Some(Int(level));
    // members 4 (+0x10, 5 x {i8 ability, 16 x u32 option}) and 5 (+0x164, 32 x u32 option): what the Guardian can
    // do. Without them it had no grenade, melee or super, and a relic in its hands did not strike.
    let options = |of: &[u32], len: usize| {
        let hash = |i: usize| of.get(i).copied().unwrap_or(crate::sensor::NONE_HASH as u32);
        Some(Array((0..len).map(|i| Some(Int(hash(i) as i64))).collect()))
    };
    let (each, own) = abilities(items);
    m[4] = Some(Array(each.iter().map(|(id, of)| Some(Struct(vec![Some(Int(*id as i64)), options(of, 16)]))).collect()));
    m[5] = options(&own, 32);
    m[6] = Some(Array(entries));
    // member 12 (+0x808, 0x80804703: 16 x {i8 stat index, i32 value}, -1 = unused): the
    // character's own stats (Light, armor, ...), by their row in the stat table (item_stats::character_stats)
    let mut list: Vec<Option<Value>> = stats
        .iter()
        .map(|&(row, value)| Some(Struct(vec![Some(Int(row as i64)), Some(Int(value as i64))])))
        .take(16)
        .collect();
    list.resize(16, Some(Struct(vec![Some(Int(-1)), Some(Int(0))])));
    m[12] = Some(Array(list));
    // members 9-11 (16 x i16 each, character data +0x1400 / +0x1420 / +0x1440): the active
    // perks of the primary, special and heavy weapon, which 0x910C60 gives the weapon's
    // configuration; member 8 (32 x i16, +0x13C0): the active perks of everything else worn,
    // which 0x912240 gives the player's. Rows of the perk table, -1 = unused.
    const WEAPONS: [u8; 3] = [2, 3, 4];
    m[8] = Some(perk_list(items, 32, |row| !row.slot.is_some_and(|s| WEAPONS.contains(&s))));
    for (member, code) in [(9usize, 2u8), (10, 3), (11, 4)] {
        m[member] = Some(perk_list(items, 16, |row| row.slot == Some(code)));
    }
    // members 13-15 (0x80804703 at +0x888 / +0x908 / +0x988: 16 x {i8 stat index, i32 value},
    // -1 = unused): the primary, special and heavy weapon's stats. The character data keeps
    // them at +0x14E0 / +0x1560 / +0x15E0 (loadout + 0xC58, like the perk lists, members 9-11
    // -> +0x1400) and the player configuration (0x910C60) turns them into the weapon's
    // numbers (magazine, reserve ammo, ...). Traced with D1_TRACE_GEAR: the weapon configs'
    // stat slots carry these values.
    for (member, code) in [(13usize, 2u8), (14, 3), (15, 4)] {
        let stats = equipped(items).map(|(_, row)| row).find(|it| it.slot == Some(code)).map(|it| it.stats.clone()).unwrap_or_default();
        let mut list: Vec<Option<Value>> = stats
            .iter()
            .take(16)
            .map(|[k, v]| Some(Struct(vec![Some(Int(*k)), Some(Int(*v))])))
            .collect();
        list.resize(16, Some(Struct(vec![Some(Int(-1)), Some(Int(0))])));
        m[member] = Some(Array(list));
    }
    Struct(m)
}

/// Inventory item 0x80801732 (family 4 slot 3): {i64 instance id, {i64 owner character, i2
/// location}, {i32 quantity, i32, i16}, i16 item index @+0x24, ...}. The game finds a
/// loadout entry's item through its instance id (0x56DC00).
pub const TYPE_ITEM: &str = "0x80801732";

/// Member 1 (0x80801920) is the item's owner {i64 id, i2 scope (-1..2)}. Its scope values are
/// read as the progression definitions' scope byte (docs/investment.md: 0 the account, 1 the
/// character, 2 an item): a character's items, equipped or carried, are what the game accepts
/// with 1 and the character's id; the vault's items are the account's (0, the account id).
/// The client code that reads the scope is not traced.
pub const OWNER_ACCOUNT: i64 = 0;
pub const OWNER_CHARACTER: i64 = 1;

/// The item objects for a character's items.
pub fn item_values(ch: &crate::account::Character, items: &[crate::account::Item]) -> Vec<(i64, Value)> {
    values_of(ch.id, OWNER_CHARACTER, items, Some(ch))
}

/// The item objects for items of an owner of the given scope.
pub fn owned_item_values(owner: i64, scope: i64, items: &[crate::account::Item]) -> Vec<(i64, Value)> {
    values_of(owner, scope, items, None)
}

fn values_of(owner: i64, scope: i64, items: &[crate::account::Item], ch: Option<&crate::account::Character>) -> Vec<(i64, Value)> {
    use Value::*;
    items
        .iter()
        .filter_map(|inst| by_hash(inst.hash).map(|row| (inst, row)))
        // a stack has no instance and no item object (inventory.rs)
        .filter(|(_, row)| row.unique)
        .map(|(inst, row)| {
            let mut m = vec![None; 8];
            m[0] = Some(Int(inst.id));
            m[1] = Some(Struct(vec![Some(Int(owner)), Some(Int(scope))]));
            // member 2 (@0x18, 0x80801711) {i32 level, i32, i16 quality}: what the client computes
            // the item's attack or defense from (00281a20: the stat's curve at level + (quality +
            // the grid's bonus) / 10; level 60 is 400). Bungie.net's itemLevel and qualityLevel.
            // The second i32 is read by the same function in place of the level when 0x14D0
            // returns 1, which it never does in this build; research on the 2014 builds names it
            // the required level (third_party tiger_test_harness), so that is what goes there.
            // An item the backend made itself has no level yet (rewards are not built).
            let rep = inst.reported.as_ref();
            let (level, equip, quality) = rep.map_or((0, 0, 0), |r| (r.item_level, r.equip_level, r.quality_level));
            m[2] = Some(Struct(vec![Some(Int(level as i64)), Some(Int(equip as i64)), Some(Int(quality as i64))]));
            m[3] = Some(Int(row.index));
            // member 5 (@0x38, 0x80801846) instance data: member 0 (0x8080176B) the item's own
            // progression record (scope 2; 0027a080 walks these records for each inventory row),
            // member 2 (i16 @+0x20) the talent grid, member 3 (@+0x22) the 36 node bytes and
            // member 4 (@+0x46) the 8 roll bytes (instance_bytes). Member 1 (5 x {2 x i8, i8}
            // @+0x10) the ability slots, for the grids that have them (grid_slots). Member 5 (u8 @+0x4E) is the grid's material choice
            // (material_choice). A roll byte that weights a stat
            // (0x286CE0 scales a grid stat between its minimum and maximum by roll byte / 255) is
            // the one that gives the stat Bungie.net reports (item_stats::solve).
            let mut data = vec![None; 6];
            if let Some(r) = inst.record {
                data[0] = Some(Struct(vec![Some(Int(r.total as i64)), Some(Int(r.accumulator_a as i64)),
                                           Some(Int(r.accumulator_b as i64)), Some(Int(r.progression as i64))]));
            }
            let grid = row.talent_grid.and_then(|g| Some((g, grids().get(g as usize)?)));
            if let (Some((g, grid)), Some(rep)) = (grid, rep) {
                // (the import notes an instance whose node states do not fit the grid; it is
                // then served without one)
                if let Ok((nodes, rolls)) = instance_of(row, grid, rep) {
                    data[2] = Some(Int(g));
                    data[3] = Some(Array(nodes.iter().map(|&b| Some(Int(b as i64))).collect()));
                    data[4] = Some(Array(rolls.iter().map(|&b| Some(Int(b as i64))).collect()));
                    if let Ok(choice) = rep.choice.map_or_else(|| material_choice(grid, &rep.materials), Ok) {
                        data[5] = Some(Int(choice as i64));
                    }
                    if grid.nodes.iter().any(|n| !n.slots.is_empty()) {
                        match ability_slots(grid, &nodes, &rolls, rep.slots) {
                            Ok(slots) => data[1] = Some(Array(slots.iter().map(|p| {
                                Some(Struct(vec![Some(Array(vec![Some(Int(p[0] as i64)), Some(Int(p[1] as i64))])), Some(Int(p[2] as i64))]))
                            }).collect())),
                            Err(e) => tracing::warn!("item {}: no ability slots: {e}", inst.id),
                        }
                    }
                }
            }
            if data.iter().any(Option::is_some) {
                m[5] = Some(Struct(data));
            }
            m[7] = crate::quests::values(ch, inst).map(|v| Array(v.into_iter().map(|n| Some(Int(n as i64))).collect()));
            (inst.id, Struct(m))
        })
        .collect()
}

/// Light's hash (stat table row 0).
#[cfg(test)]
pub const LIGHT_STAT: u32 = 2391494160;

/// Equipment slot order (definitions manager vtable +0x100: 17 rows {bucket hash, item slot
/// code @+5}): subclass, helmet, gauntlets, chest, legs, class item, primary, special, heavy,
/// ship, sparrow, ghost, emblem, shader, emote, horn, artifact.
pub const EQUIPMENT_SLOTS: [u8; 17] = [6, 7, 8, 9, 10, 11, 2, 3, 4, 12, 13, 14, 25, 27, 28, 30, 36];

/// The unlock expression of an equipment slot (investment root +0x1b8, the list behind
/// definitions manager +0x100 and +0x3d0: 17 rows of 0x38 bytes {u32 bucket hash, u8, u8 item
/// slot code @+5, expression @+8, a second expression @+0x18 that no row has}). The can-equip
/// check (00269a50) refuses an item whose slot's expression does not hold (reason 0x20).
pub fn slot_unlock(row: i64) -> Vec<crate::progression::UnlockOp> {
    let b = crate::progression::tag(0x1b8);
    let (n, s) = crate::progression::tag_array(b, 8);
    if row < 0 || row >= n {
        return vec![];
    }
    crate::progression::expression(b, s + 0x38 * row as usize + 8)
}

/// The unlock flags that are true wherever this item is equipped: those of its slot's
/// expression and of its own requirement lists, for the expressions that are nothing but
/// flags joined by "and" (opcodes 1 and 4). The second number counts the expressions that are
/// something else, from which no single flag follows.
pub fn equip_flags(item: &Item) -> (Vec<i32>, usize) {
    let slot = item.equipment_row.map(slot_unlock).unwrap_or_default();
    let (mut flags, mut other) = (vec![], 0);
    for e in std::iter::once(&slot).chain(&item.requirements).filter(|e| !e.is_empty()) {
        if e.iter().all(|op| op.opcode == 1 || op.opcode == 4) {
            flags.extend(e.iter().filter(|op| op.opcode == 1).map(|op| op.operand));
        } else {
            other += 1;
        }
    }
    (flags, other)
}

/// The active character's equipped item ids (0x80801714 member 5 at +0x2B80, 0x808045DA:
/// 20 x i64 in equipment slot order; iterated by c_investment_character_equipment_const_iterator
/// 0x269230, which resolves each id to its inventory item).
pub fn equipment_value(items: &[crate::account::Item]) -> Value {
    use Value::*;
    let mut ids = vec![0i64; 20];
    for (inst, row) in equipped(items) {
        if let Some(p) = row.slot.and_then(|code| EQUIPMENT_SLOTS.iter().position(|&s| s == code)) {
            ids[p] = inst.id;
        }
    }
    Array(ids.into_iter().map(|i| Some(Int(i))).collect())
}

/// The active character's inventory (0x80801714 member 3 at +0x30, 0x80800F9F; inventory.rs).
/// This is the list the game treats as "items the character has": the world tag loader's
/// character-instance filler (0x576410 -> 0x554B90) walks all 340 entries and, for each with an
/// instance id, loads the item's gear (0x5551A0 with the definition's +0x58 index), checking
/// equipped ones against the equipment (0x269750). Without it the in-world weapons, the ship
/// and the item slots have nothing loaded.
pub fn inventory_value(items: &[crate::account::Item], lost: &[crate::account::Item]) -> Value {
    let (entries, errors) = crate::inventory::character_entries(items, lost);
    for e in errors {
        tracing::warn!("character inventory: {e}");
    }
    crate::inventory::list_value(&entries)
}


#[cfg(test)]
mod tests {
    use super::*;

    /// A Guardian without weapons has none: object record 0 is the Ghost (B0367: it stayed in the hand).
    #[test]
    fn an_empty_slot_names_no_object() {
        let Value::Struct(m) = loadout_value(&[], 1, &[]) else { panic!() };
        let Some(Value::Array(entries)) = &m[6] else { panic!() };
        for e in entries {
            let Some(Value::Struct(e)) = e else { panic!() };
            assert_eq!([&e[0], &e[1], &e[2]].map(|v| v.as_ref().unwrap().int()), [0, -1, -1]);
        }
    }

    #[test]
    fn item_table_from_the_packages() {
        let all = items();
        assert_eq!(all.len(), 8609);
        let g = &all[2085];
        assert_eq!((g.hash, g.name.as_deref(), g.slot, g.tier, g.pattern, g.base), (1274330687, Some("Gjallarhorn"), Some(4), Some(5), Some(39), Some(1229)));
        assert_eq!(g.gear, vec![[5, 4066], [6, 4067]]);
        assert_eq!(g.stats[..3], [[11, 0], [0, 0], [28, 20]]);
        let robe = &all[1234];
        assert_eq!((robe.name.as_deref(), robe.slot, robe.class.as_deref(), robe.level), (Some("Robe of the Exodus"), Some(9), Some("warlock"), 20));
        // an item with no equip block is not equipment, whatever its slot code
        assert!(all.iter().filter(|it| it.slot.is_some()).count() == 5296);
    }

    /// Activation and swaps on a made-up grid: one node with one step, one picked at random
    /// from three steps, one that advances through three, one that activates by an unlock, and
    /// two of one exclusive set.
    #[test]
    fn node_requests() {
        let node = |steps, roll, flags, set| GridNode { steps, roll, flags, variants: vec![1; steps], gives: HashMap::new(), costs: HashMap::new(), set, slots: HashMap::new(), options: HashMap::new(), auto: None };
        let grid = Grid {
            hash: 9,
            nodes: vec![node(1, None, 0, None), node(3, Some(0), 0, None), node(3, None, 0, None), node(1, None, 4, None),
                        node(1, None, 0, Some(5)), node(1, None, 0, Some(5))],
            choices: 0,
            rolls: vec![],
            progression: -1,
        };
        let mut n = vec![(false, 0, 0), (false, 2, 0), (false, 0, 0), (false, 0, 0), (true, 0, 0), (false, 0, 0)];
        let bytes = |n: &[(bool, i32, i32)]| node_bytes(&grid, n).unwrap().0[..6].to_vec();
        assert_eq!(bytes(&n), [0, 0, 0, 0, 1, 0]);
        activate_node(&grid, &mut n, 0).unwrap();
        activate_node(&grid, &mut n, 1).unwrap();
        activate_node(&grid, &mut n, 2).unwrap();
        assert_eq!(bytes(&n), [1, 3, 1, 0, 1, 0]);
        // once is all for one step and for a random pick; step by step to the last
        assert!(activate_node(&grid, &mut n, 0).is_err() && activate_node(&grid, &mut n, 1).is_err());
        activate_node(&grid, &mut n, 2).unwrap();
        activate_node(&grid, &mut n, 2).unwrap();
        assert!(activate_node(&grid, &mut n, 2).is_err());
        assert_eq!(bytes(&n), [1, 3, 3, 0, 1, 0]);
        // an unlock's node, a node whose set has another active, a node that is not there
        assert!(activate_node(&grid, &mut n, 3).is_err() && activate_node(&grid, &mut n, 5).is_err() && activate_node(&grid, &mut n, 6).is_err());
        // a swap moves the set's byte; to a node with no set, or to the active one, it is refused
        swap_node(&grid, &mut n, 5).unwrap();
        assert_eq!(bytes(&n), [1, 3, 3, 0, 0, 1]);
        assert!(swap_node(&grid, &mut n, 5).is_err() && swap_node(&grid, &mut n, 0).is_err());
        let before = n.clone();
        assert!(activate_node(&grid, &mut n, 4).is_err());
        assert_eq!(n, before);
    }

    /// The ghost shells' grid (1342): four material choices, its upgrade nodes cost Glimmer and
    /// one of four materials by choice, as Bungie.net lists them for a saved account's shells.
    #[test]
    fn material_choices() {
        // Bungie.net's hashes of the materials (several items share some of these names)
        let hash = |n: &str| match n {
            "Glimmer" => 3159615086,
            "Spinmetal" => 2882093969,
            "Relic Iron" => 3242866270,
            "Helium Filaments" => 1797491610,
            "Spirit Bloom" => 2254123540,
            _ => panic!("{n}"),
        };
        let named = |n: &str| by_hash(hash(n)).unwrap().index;
        let glimmer = Cost { item: named("Glimmer"), count: 400, flags: 0x101 };
        assert_eq!(requirement_set(642), vec![glimmer, Cost { item: named("Relic Iron"), count: 5, flags: 1 }]);
        assert_eq!(requirement_set(644)[1].item, named("Spirit Bloom"));
        let grid = &grids()[1342];
        assert_eq!((grid.choices, &grid.nodes[5].costs[&0]), (4, &vec![641, 642, 643, 644]));
        let costs = |m: &str| vec![(5, vec![(hash("Glimmer"), 400), (hash(m), 5)])];
        assert_eq!(material_choice(grid, &costs("Spinmetal")), Ok(0));
        assert_eq!(material_choice(grid, &costs("Relic Iron")), Ok(1));
        assert_eq!(material_choice(grid, &costs("Helium Filaments")), Ok(2));
        assert_eq!(material_choice(grid, &[]), Ok(0));
        // node 6 costs one set (638) whatever the choice
        let six: Vec<_> = requirement_set(638).iter().map(|c| (items()[c.item as usize].hash, c.count)).collect();
        let mut both = costs("Helium Filaments");
        both.push((6, six));
        assert_eq!(material_choice(grid, &both), Ok(2));
        // two nodes that want different choices, or a cost no set has
        let mut clash = costs("Spinmetal");
        clash.push((3, vec![(hash("Glimmer"), 400), (hash("Relic Iron"), 5)]));
        assert!(material_choice(grid, &clash).is_err());
        assert!(material_choice(grid, &[(5, vec![(hash("Glimmer"), 401)])]).is_err());
    }
}

#[cfg(test)]
mod stat_tests {
    use super::*;

    #[test]
    fn stat_rows() {
        // Light is row 0 (definitions globals +0x140); defense, intellect and optics as the item
        // table's stat lists number them
        assert_eq!(stat_index(LIGHT_STAT), Some(0));
        assert_eq!((stat_index(3897883278), stat_index(144602215), stat_index(3555269338)), (Some(1), Some(5), Some(28)));
        assert_eq!(stat_index(1), None);
    }

    #[test]
    fn grid_bytes() {
        let node = |steps, roll, variants: &[i64]| GridNode { steps, roll, flags: 0, variants: variants.to_vec(), gives: HashMap::new(), costs: HashMap::new(), set: None, slots: HashMap::new(), options: HashMap::new(), auto: None };
        let grid = Grid {
            hash: 7,
            nodes: vec![
                node(1, None, &[1]),          // plain
                node(1, Some(2), &[3]),       // variant 2 of 3 on roll byte 2
                node(1, Some(2), &[5]),       // variant 4 of 5 on the same byte
                node(3, Some(-1), &[1, 1, 1]), // a random pick with no roll byte
                node(4, Some(5), &[1, 1, 1, 1]), // a pick on roll byte 5
                node(3, None, &[1, 1, 1]),    // step by step
            ],
            choices: 0,
            rolls: vec![],
            progression: -1,
        };
        let states = [(true, 0, 0), (false, 2, 0), (true, 4, 0), (true, 1, 0), (false, 3, 0), (true, 1, 0)];
        let (nodes, rolls) = instance_bytes(&grid, &states).unwrap();
        // roll byte 2 is the smallest with b % 3 == 2 and b % 5 == 4: 14
        assert_eq!((&nodes[..6], rolls), (&[1u8, 0, 1, 2, 0, 2][..], [0, 0, 14, 0, 0, 3, 0, 0]));
        // refused: a node count that is not the grid's, a variant or step the node does not have,
        // two nodes that want different variants of the same count from one byte
        assert!(instance_bytes(&grid, &states[..5]).is_err());
        let mut bad = states;
        bad[1].1 = 3;
        assert!(instance_bytes(&grid, &bad).is_err());
        bad = states;
        bad[5].1 = 3;
        assert!(instance_bytes(&grid, &bad).is_err());
        bad = states;
        bad[0].1 = 1;
        assert!(instance_bytes(&grid, &bad).is_err());
        let clash = Grid { hash: 8, nodes: vec![node(1, Some(0), &[2]), node(1, Some(0), &[2])], choices: 0, rolls: vec![], progression: -1 };
        assert!(instance_bytes(&clash, &[(true, 0, 0), (true, 1, 0)]).is_err());
        // the committed table: 1405 grids, none with more nodes than an instance has bytes, and
        // every roll byte index within the 8 (or -1)
        assert_eq!(grids().len(), 1405);
        assert!(grids().iter().all(|g| g.nodes.len() <= 36 && g.nodes.iter().all(|n| n.roll.is_none_or(|r| (-1..8).contains(&r)))));
        assert_eq!(by_hash(3490124916).unwrap().talent_grid, Some(1249));
    }

    #[test]
    fn equip_requirements() {
        let op = |opcode, operand| crate::progression::UnlockOp { opcode, operand };
        // the slots' expressions: the weapons' flags, the artifact's two; armour has none
        assert_eq!(slot_unlock(6), [op(1, 2503)]);
        assert_eq!(slot_unlock(16), [op(1, 4998), op(1, 2566), op(4, -1)]);
        assert!(slot_unlock(1).is_empty() && slot_unlock(17).is_empty() && slot_unlock(-1).is_empty());
        // an artifact: its slot's flags and its own
        let artifact = by_hash(327933420).unwrap();
        assert_eq!((artifact.equipment_row, &artifact.requirements), (Some(16), &vec![vec![op(1, 5000)]]));
        assert_eq!(equip_flags(artifact), (vec![4998, 2566, 5000], 0));
        // an emote (slot without an expression); a weapon whose second list says "not": no
        // single flag follows from that one
        assert_eq!(equip_flags(by_hash(4264299181).unwrap()), (vec![3263], 0));
        let primary = by_hash(3490124916).unwrap();
        assert_eq!(primary.requirements.len(), 2);
        assert_eq!(equip_flags(primary), (vec![2503, 2529], 1));
        // an item that cannot be equipped has none
        assert_eq!(equip_flags(items().iter().find(|i| i.equipment_row.is_none()).unwrap()), (vec![], 0));
    }

    #[test]
    fn perk_rows() {
        // a simulated perk has its row; a perk the game does not simulate (no sandbox perk in
        // its row: flag 0) and an unknown hash have none
        assert_eq!(perk_index(1863078623), Some(397));
        assert_eq!(perk_index(2144441188), None);
        assert_eq!(perk_index(1), None);
        let b = crate::progression::tag(0x4d8);
        let (n, s) = crate::progression::tag_array(b, 8);
        let simulated = (0..n as usize).filter(|&i| perk_index(crate::progression::u32_at(b, s + 8 * i)).is_some()).count();
        assert_eq!((n, simulated), (1058, 641));
    }
}
