//! A new item's talent grid instance, as the client makes one: grid instance init (00283b20)
//! and the node auto-activation it runs (talent_grid_auto_activate, 00283da0 with "unlocks
//! count" set and nothing to apply to). The backend makes items the client did not report (a new
//! character's subclass, rewards) with it. Checked against the original on the subclass grids and
//! on synthetic grid tags: tests/replay/verify_backend_grid_init.py.
//!
//! Init starts from the instance type's default (the client copies it from 0295b490, set from the
//! type's reflection data at run time; `TEMPLATE_SLOTS`), sets the grid row and its progression,
//! then draws from one random state (an LCG: state * 0x19660d + 0x3c6ef35f, the value its top 16
//! bits): the material choice when the grid has two or more (`choice = r * choices >> 16`), then
//! each roll byte (`r * (max + 1) >> 16`). Auto-activation then walks the nodes in order. A node
//! whose flags have bit 0 or 1 (by level) or bit 2 (by unlock) is skipped when another node of its
//! exclusive set is active (00284ca0). A node with one step or no roll pointer takes steps while
//! the next one is unlocked: by level, its level byte at most the rank of the instance's own
//! progression record (00274e30 on a record at 0: the steps that cost nothing), or by unlock, every
//! expression of its list holding (0028ea60). Any other node, while not picked, is picked by its
//! block (node +0x30: a level and a list, which no grid of 01.33 has) the same way, and takes the
//! step its roll byte gives (roll byte % steps) or, with no roll byte index, a random one (`r *
//! steps >> 16`). When a node activated, the ability slots are computed (grid_slots).

use crate::gear::Grid;
use crate::grid_slots::{Place, EMPTY};
use crate::progression::{UnlockOp, UnlockState};

/// What makes a node that activates by itself activate: each step's level byte (step +0x34) and
/// unlock expressions (step +0x10), and for a node picked at random, its block (node +0x30).
#[derive(Clone, Debug, PartialEq)]
pub struct Auto {
    pub levels: Vec<u8>,
    pub lists: Vec<Vec<Vec<UnlockOp>>>,
    pub block: Option<(u8, Vec<Vec<UnlockOp>>)>,
}

/// talent_grids.tsv's text of a list of expressions: `&`-separated, each `;`-separated
/// `opcode,operand`.
pub fn unlock_list(text: &str) -> Vec<Vec<UnlockOp>> {
    text.split('&')
        .filter(|e| !e.is_empty())
        .map(|e| {
            e.split(';')
                .map(|op| {
                    let (opcode, operand) = op.split_once(',').expect("opcode,operand");
                    UnlockOp { opcode: opcode.parse().expect("opcode"), operand: operand.parse().expect("operand") }
                })
                .collect()
        })
        .collect()
}

/// The slots of the instance type's default (0295b490 +0x10): empty, as the game holds them
/// (read in the game: docs/backend-accounts.md, "Ability slots").
pub const TEMPLATE_SLOTS: [Place; 5] = [EMPTY; 5];

/// A new instance: node bytes, roll bytes, material choice and ability slots.
#[derive(Clone, Debug, PartialEq)]
pub struct NewInstance {
    pub nodes: [u8; 36],
    pub rolls: [u8; 8],
    pub choice: u8,
    pub slots: [Place; 5],
}

fn next(rng: &mut u32) -> u32 {
    *rng = rng.wrapping_mul(0x19660d).wrapping_add(0x3c6ef35f);
    *rng >> 16
}

/// The rank a record at `total` has on a progression (00274e30): -1 without the progression or
/// steps; else the steps the total pays for in order (a repeating progression repeats its last).
pub fn rank(progression: i16, total: i32) -> Result<i32, String> {
    let Some(def) = crate::progression::definitions().progression(progression) else { return Ok(-1) };
    let n = def.steps.len();
    if n == 0 {
        return Ok(-1);
    }
    let (mut rank, mut left, mut i) = (0i32, total, 0usize);
    while i < n {
        let cost = def.steps[i].cost;
        if left < cost {
            return Ok(rank);
        }
        i += 1;
        if def.repeat_last && i > n - 1 {
            i = n - 1;
            if cost <= 0 {
                return Err(format!("progression {progression} repeats a step that costs {cost}: the client never ends (B0205)"));
            }
        }
        rank += 1;
        left = left.wrapping_sub(cost);
    }
    Ok(rank)
}

/// Every expression of the list holds (0028ea60; the first that does not ends it).
fn all_hold(list: &[Vec<UnlockOp>], state: &dyn UnlockState) -> Result<bool, String> {
    for e in list {
        if crate::progression::evaluate(e, state).map_err(|_| "an unlock expression traps (B0203)")? == 0 {
            return Ok(false);
        }
    }
    Ok(true)
}

/// A new instance of `grid` (00283b20, then 00283da0), drawing from `rng`, with the unlock state
/// of the character it is made for (None: the client's init with no context).
pub fn new_instance(grid: &Grid, rng: &mut u32, unlocks: Option<&dyn UnlockState>) -> Result<NewInstance, String> {
    let mut out = NewInstance { nodes: [0; 36], rolls: [0; 8], choice: 0, slots: TEMPLATE_SLOTS };
    if grid.choices >= 2 {
        out.choice = (next(rng) * grid.choices as u32 >> 16) as u8;
    }
    if grid.rolls.len() > 8 {
        return Err(format!("grid {}: {} roll bytes", grid.hash, grid.rolls.len()));
    }
    for (i, &max) in grid.rolls.iter().enumerate() {
        out.rolls[i] = (next(rng) * (max as u32 + 1) >> 16) as u8;
    }
    if grid.nodes.len() > 36 {
        return Err(format!("grid {}: {} nodes", grid.hash, grid.nodes.len()));
    }
    let rank = if grid.progression != -1 { rank(grid.progression, 0)? } else { 0 };
    let mut activated = false;
    for (n, node) in grid.nodes.iter().enumerate() {
        let Some(auto) = &node.auto else { continue };
        if node.flags & 7 == 0 {
            continue;
        }
        if let Some(set) = node.set {
            if grid.nodes.iter().enumerate().any(|(i, o)| i != n && o.set == Some(set) && out.nodes[i] != 0) {
                continue;
            }
        }
        let by_level = node.flags & 3 != 0;
        let by_unlock = node.flags & 4 != 0;
        if node.roll.is_none() || node.steps < 2 {
            while (out.nodes[n] as usize) < node.steps {
                let step = out.nodes[n] as usize;
                let mut open = false;
                if let (true, Some(state)) = (by_unlock, unlocks) {
                    open = all_hold(auto.lists.get(step).map_or(&[][..], Vec::as_slice), state)?;
                }
                if by_level && (*auto.levels.get(step).ok_or("a step without a level")? as i32) <= rank {
                    open = true;
                }
                if !open {
                    break;
                }
                out.nodes[n] += 1;
                activated = true;
            }
        } else if out.nodes[n] == 0 {
            let mut unlocked = false;
            if let (true, Some(state)) = (by_unlock, unlocks) {
                unlocked = match &auto.block {
                    Some((_, list)) => all_hold(list, state)?,
                    None => true,
                };
            }
            let by_rank = by_level && auto.block.as_ref().is_none_or(|(level, _)| *level as i32 <= rank);
            if by_rank || unlocked {
                let pick = match node.roll {
                    Some(r) if r != -1 => {
                        let byte = *out.rolls.get(r as usize).ok_or_else(|| format!("roll byte index {r}"))?;
                        byte as usize % node.steps
                    }
                    _ => (next(rng) * (node.steps as u8 as u32) >> 16) as usize,
                };
                out.nodes[n] = pick as u8 + 1;
                activated = true;
            }
        }
    }
    if activated {
        out.slots = crate::grid_slots::slots(grid, &out.nodes, &out.rolls, TEMPLATE_SLOTS)?;
    }
    Ok(out)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::gear::{grids, GridNode};
    use crate::grid_slots::SlotEntry;
    use crate::progression::Unlocks;

    #[derive(serde::Deserialize)]
    struct Node {
        steps: usize,
        roll: Option<i8>,
        variants: Vec<i64>,
        slots: Vec<(usize, usize, Vec<(i8, i8, i8, i8, i8)>)>,
        flags: u32,
        set: Option<u32>,
        auto: Option<AutoDef>,
    }
    #[derive(serde::Deserialize)]
    struct AutoDef {
        levels: Vec<u8>,
        lists: Vec<Vec<Vec<(i8, i32)>>>,
        block: Option<(u8, Vec<Vec<(i8, i32)>>)>,
    }
    #[derive(serde::Deserialize)]
    struct Def {
        nodes: Vec<Node>,
        rolls: Vec<u8>,
        choices: u8,
        progression: i16,
    }
    #[derive(serde::Deserialize)]
    struct Case {
        /// a real grid's row (its definition must be the table's), or None: the case's own grid
        grid: Option<usize>,
        def: Def,
        state: Option<usize>,
        seed: u32,
    }
    #[derive(serde::Deserialize)]
    struct Input {
        states: Vec<Unlocks>,
        cases: Vec<Case>,
    }
    #[derive(serde::Serialize)]
    struct Outcome {
        nodes: Vec<u8>,
        rolls: Vec<u8>,
        choice: u8,
        slots: Vec<Place>,
        progression: i16,
        rng: u32,
    }

    fn ops(list: &[Vec<(i8, i32)>]) -> Vec<Vec<UnlockOp>> {
        list.iter().map(|e| e.iter().map(|&(opcode, operand)| UnlockOp { opcode, operand }).collect()).collect()
    }

    fn build(d: &Def) -> Grid {
        let nodes = d.nodes.iter().map(|n| GridNode {
            steps: n.steps,
            roll: n.roll,
            flags: n.flags,
            variants: n.variants.clone(),
            gives: Default::default(),
            costs: Default::default(),
            set: n.set,
            slots: n.slots.iter().filter(|(_, _, e)| !e.is_empty()).map(|(k, v, e)| {
                ((*k, *v), e.iter().map(|&(id, slot, a, b, c)| SlotEntry { id, slot, refers: [a, b, c] }).collect())
            }).collect(),
            options: Default::default(),
            auto: n.auto.as_ref().map(|a| Auto {
                levels: a.levels.clone(),
                lists: a.lists.iter().map(|l| ops(l)).collect(),
                block: a.block.as_ref().map(|(level, l)| (*level, ops(l))),
            }),
        });
        Grid { hash: 0, nodes: nodes.collect(), choices: d.choices, rolls: d.rolls.clone(), progression: d.progression }
    }

    /// Every grid's new instances, stored as node states (gear::node_states), give back their
    /// node bytes, and their rolls give every rolled node its step or variant.
    #[test]
    fn node_states_invert_node_bytes() {
        let state = crate::rewards::unlock_state(&[], 1500000000);
        let (mut made, mut active) = (0, 0);
        for grid in grids() {
            for seed in 0..8u32 {
                let mut rng = seed.wrapping_mul(0x9e3779b9);
                let Ok(i) = new_instance(grid, &mut rng, Some(&state)) else { continue };
                let nodes = crate::gear::node_states(grid, &i.nodes, &i.rolls);
                let (bytes, wanted) = crate::gear::node_bytes(grid, &nodes).unwrap();
                assert_eq!(bytes, i.nodes, "grid {}", grid.hash);
                for (r, w) in wanted.iter().enumerate() {
                    assert!(w.iter().all(|&(m, v)| i.rolls[r] as i64 % m == v), "grid {} roll {r}", grid.hash);
                }
                made += 1;
                active += i.nodes.iter().filter(|&&b| b > 0).count();
            }
        }
        assert!(made > 10000 && active > 10000, "{made} instances, {active} active nodes");
    }

    /// A new character's starting subclass: the record on its grid's progression, nodes that
    /// activate at rank 0, and its ability slots filled; served in the item's instance data.
    #[test]
    fn starting_subclasses_get_an_instance() {
        let state = crate::rewards::unlock_state(&[], 1500000000);
        for class in 0..3 {
            let mut item = crate::account::Item { id: 0x4D31_0000_0000_0100 + class, hash: crate::gear::starting_subclass(class),
                quantity: 1, equipped: true, primary: None, record: None, reported: None, progress: vec![], marks: 0 };
            crate::gear::make_instance(&mut item, &state).unwrap();
            let rep = item.reported.as_ref().unwrap();
            let grid = grids().iter().find(|g| g.hash == rep.talent_grid).unwrap();
            assert_eq!(item.record.unwrap().progression, grid.progression);
            assert!(rep.nodes.iter().any(|n| n.0), "class {class}: no node active");
            assert!(rep.slots.unwrap().iter().any(|p| p[0] >= 0), "class {class}: no ability slot");
            let values = crate::gear::owned_item_values(1, crate::gear::OWNER_CHARACTER, std::slice::from_ref(&item));
            let crate::invest::Value::Struct(m) = &values[0].1 else { panic!() };
            let Some(crate::invest::Value::Struct(data)) = &m[5] else { panic!("no instance data") };
            assert!(data[0].is_some() && data[1].is_some() && data[2].is_some() && data[3].is_some() && data[5].is_some());
            // and the loadout tells the game what the Guardian can do
            let (each, _) = crate::gear::abilities(std::slice::from_ref(&item));
            let slots = rep.slots.unwrap();
            assert!(each.iter().zip(slots).all(|((id, _), p)| (*id >= 0) == (p[0] >= 0)), "class {class}: {each:?} for {slots:?}");
            let crate::invest::Value::Struct(l) = crate::gear::loadout_value(std::slice::from_ref(&item), 1, &[]) else { panic!() };
            assert!(matches!(&l[4], Some(crate::invest::Value::Array(a)) if a.len() == 5));
            assert!(matches!(&l[5], Some(crate::invest::Value::Array(a)) if a.len() == 32));
        }
    }

    /// The cases tests/replay/verify_backend_grid_init.py ran through the original 00283b20
    /// (D1_GRID_INIT_REPLAY: a directory with cases.json; results.json is written there).
    #[test]
    #[ignore]
    fn replay_cases() {
        let dir = std::path::PathBuf::from(std::env::var("D1_GRID_INIT_REPLAY").expect("D1_GRID_INIT_REPLAY"));
        let input: Input = serde_json::from_slice(&std::fs::read(dir.join("cases.json")).unwrap()).unwrap();
        let out: Vec<Option<Outcome>> = input
            .cases
            .iter()
            .map(|c| {
                let own = build(&c.def);
                let grid = match c.grid {
                    Some(row) => {
                        let table = &grids()[row];
                        // the table's grid is the tag's
                        assert_eq!((table.choices, &table.rolls, table.progression, table.nodes.len()),
                                   (own.choices, &own.rolls, own.progression, own.nodes.len()), "grid {row}");
                        for (a, b) in table.nodes.iter().zip(&own.nodes) {
                            assert_eq!((a.steps, a.roll, a.flags, &a.variants, a.set, &a.slots, &a.auto),
                                       (b.steps, b.roll, b.flags, &b.variants, b.set, &b.slots, &b.auto), "grid {row}");
                        }
                        table
                    }
                    None => &own,
                };
                let mut rng = c.seed;
                let state = c.state.map(|k| &input.states[k] as &dyn UnlockState);
                new_instance(grid, &mut rng, state).ok().map(|i| Outcome {
                    nodes: i.nodes.to_vec(),
                    rolls: i.rolls.to_vec(),
                    choice: i.choice,
                    slots: i.slots.to_vec(),
                    progression: grid.progression,
                    rng,
                })
            })
            .collect();
        std::fs::write(dir.join("results.json"), serde_json::to_vec(&out).unwrap()).unwrap();
    }
}
