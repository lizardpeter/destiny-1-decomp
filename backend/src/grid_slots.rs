//! An item's ability slots: talent grid instance member 1 (instance data +0x10, 5 x {2 x i8,
//! i8}), as the client computes it (00284290, run by grid instance init 00283b20 when a node
//! activates). Only the subclass grids have slot entries that name anything; the character's
//! build (00288500) reads the subclass item's five slots and resolves each to the entry it names
//! (00285fd0), whose id is the ability (grenade, jump, super, melee, class ability).
//!
//! A slot is a place in the grid, {node, step, entry}: an entry of a slot entry list (variant
//! +0x00, 16 bytes each: i8 node / step / entry it refers to at +8, i8 id at +0xb, i8 slot at
//! +0xc). The steps an instance has active are walked (an iterator, vtable 0190ff20: nodes in
//! order; a node with one step or no roll pointer gives its steps 0 to byte - 1, any other its
//! step byte - 1; of each step the variant the instance picked, 00284240). Entries whose id is
//! in the mask fill the slots: the mask is the ids of every active entry less the ids of the
//! entries those refer to (00283000), so a perk that upgrades an ability replaces it. Each
//! entry follows its references in variant 0 to the root it upgrades (00285e60), and of each
//! root the entry with the most references wins. Slots keep their root where they can; a root
//! with no slot goes to the slot its root entry names (+0xc), else to the first empty slot.
//! Checked against the original 00284290 on the real grids: tests/replay/verify_backend_slots.py.

use crate::gear::{Grid, GridNode};

/// A slot entry: its id (-1: none), the slot it goes to, and the {node, step, entry} it refers
/// to (-1: none).
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct SlotEntry {
    pub id: i8,
    pub slot: i8,
    pub refers: [i8; 3],
}

/// A place in the grid: {node, step, entry}.
pub type Place = [i8; 3];

/// An empty slot: the default of the slot type, which the client sets with 01017af0 (from the
/// type's reflection data, at run time). Read in the game: {-1, -1, -1} (docs/backend-accounts.md,
/// "Ability slots").
pub const EMPTY: Place = [-1, -1, -1];

/// The variant of a node an instance picked (00284240): with one step and a roll byte index,
/// that roll byte modulo step 0's variant count; else the last of step 0's variants; -1 with
/// no steps.
fn picked(node: &GridNode, rolls: &[u8; 8]) -> Result<i64, String> {
    if node.steps == 0 {
        return Ok(-1);
    }
    let count = node.variants[0];
    match node.roll {
        Some(r) if node.steps == 1 && r != -1 => {
            let byte = *rolls.get(r as usize).ok_or_else(|| format!("roll byte index {r} is past the eight roll bytes"))?;
            if count == 0 {
                return Err("a rolled node whose step has no variants".into()); // the client divides by 0
            }
            Ok((byte as i64 % count) as i8 as i64)
        }
        _ => Ok((count - 1) as i8 as i64),
    }
}

fn entries(node: &GridNode, step: usize, variant: i64) -> &[SlotEntry] {
    if variant < 0 || step >= node.variants.len() || variant >= node.variants[step] {
        return &[];
    }
    node.slots.get(&(step, variant as usize)).map_or(&[], Vec::as_slice)
}

/// The active steps as {node, step, variant the node picked}, in order (00282790).
fn active(grid: &Grid, bytes: &[u8; 36], rolls: &[u8; 8]) -> Result<Vec<(usize, usize, i64)>, String> {
    let mut out = vec![];
    for (n, node) in grid.nodes.iter().enumerate() {
        let byte = *bytes.get(n).ok_or("a grid with more than 36 nodes")? as usize;
        if byte == 0 {
            continue;
        }
        if byte > node.steps {
            return Err(format!("node {n}: byte {byte} past its {} steps", node.steps));
        }
        let variant = picked(node, rolls)?;
        let steps = if node.roll.is_none() || node.steps < 2 { 0..byte } else { byte - 1..byte };
        out.extend(steps.map(|step| (n, step, variant)));
    }
    Ok(out)
}

/// The active steps' places with what the filter keeps (00282790 with the iterator's filter).
fn walk(grid: &Grid, bytes: &[u8; 36], rolls: &[u8; 8], mut keep: impl FnMut(&SlotEntry) -> bool) -> Result<Vec<Place>, String> {
    let mut out = vec![];
    for (n, step, variant) in active(grid, bytes, rolls)? {
        for (e, entry) in entries(&grid.nodes[n], step, variant).iter().enumerate() {
            if keep(entry) {
                out.push([n as i8, step as i8, e as i8]);
            }
        }
    }
    Ok(out)
}

/// What an instance's active steps change about the abilities: (option hash, the ability's id or -1 for the
/// character's own), in the order the character build goes through them (00288500 with the iterator 0190fef0,
/// whose filter 00282f70 leaves out the entries without an option).
pub fn options(grid: &Grid, bytes: &[u8; 36], rolls: &[u8; 8]) -> Result<Vec<(u32, i8)>, String> {
    let steps = active(grid, bytes, rolls)?;
    let of = |&(n, step, variant): &(usize, usize, i64)| {
        let node = &grid.nodes[n];
        let there = variant >= 0 && node.variants.get(step).is_some_and(|c| variant < *c);
        there.then(|| node.options.get(&(step, variant as usize))).flatten()
    };
    Ok(steps.iter().filter_map(of).flatten().copied().collect())
}

/// The entry a place names, in the variant its node picked (00285fd0).
fn resolve<'a>(grid: &'a Grid, rolls: &[u8; 8], place: Place) -> Result<Option<&'a SlotEntry>, String> {
    if place.contains(&-1) || place.iter().any(|&x| x < 0) {
        return Ok(None);
    }
    let Some(node) = grid.nodes.get(place[0] as usize) else { return Ok(None) };
    if place[1] as usize >= node.steps {
        return Ok(None);
    }
    Ok(entries(node, place[1] as usize, picked(node, rolls)?).get(place[2] as usize))
}

/// The root a place upgrades and how many references lead there (00285e60): references are
/// followed in variant 0 of each step.
fn root(grid: &Grid, place: Place) -> (Place, i32) {
    let (mut at, mut depth) = (place, 0);
    if place == EMPTY {
        return (at, 0);
    }
    loop {
        let Some(node) = grid.nodes.get(at[0] as u8 as usize).filter(|_| at[0] >= 0) else { break };
        if at[1] < 0 || at[1] as usize >= node.steps || node.variants[at[1] as usize] == 0 {
            break;
        }
        let list = node.slots.get(&(at[1] as usize, 0)).map_or(&[][..], Vec::as_slice);
        let Some(entry) = (at[2] >= 0).then(|| list.get(at[2] as usize)).flatten() else { break };
        if entry.id == -1 || entry.refers.contains(&-1) {
            break;
        }
        depth += 1;
        at = entry.refers;
    }
    (at, depth)
}

fn bit(id: i8) -> Result<u128, String> {
    (id >= 0).then(|| 1u128 << id).ok_or_else(|| format!("slot entry id {id}"))
}

/// The five slots for an instance's node and roll bytes, from the slots it had (00284290).
/// Errors where the client would read past what it holds (out of this build's data).
pub fn slots(grid: &Grid, bytes: &[u8; 36], rolls: &[u8; 8], had: [Place; 5]) -> Result<[Place; 5], String> {
    // the mask (00283000): ids of the active entries, less those of the entries they refer to
    let (mut ids, mut taken) = (0u128, 0u128);
    let mut refs = vec![];
    for place in walk(grid, bytes, rolls, |_| true)? {
        let node = &grid.nodes[place[0] as usize];
        let entry = entries(node, place[1] as usize, picked(node, rolls)?)[place[2] as usize];
        if entry.id != -1 {
            ids |= bit(entry.id)?;
            if !entry.refers.contains(&-1) {
                refs.push(entry.refers);
            }
        }
    }
    for r in refs {
        if let Some(e) = resolve(grid, rolls, r)? {
            if e.id != -1 {
                taken |= bit(e.id)?;
            }
        }
    }
    let mask = ids & !taken;
    // one group per root: the deepest entry
    struct Group {
        root: Place,
        best: Place,
        depth: i32,
        used: bool,
    }
    let mut groups: Vec<Group> = vec![];
    let places = walk(grid, bytes, rolls, |e| e.id != -1 && bit(e.id).is_ok_and(|b| mask & b != 0))?;
    if places.len() > 36 {
        return Err("more than 36 slot places".into()); // the client keeps 36 (00284290's stack)
    }
    // (every id was checked by bit() above: the same steps are walked)
    for place in places {
        let (root, depth) = root(grid, place);
        let mut found = false;
        for g in groups.iter_mut().filter(|g| g.root == root) {
            found = true;
            if g.depth < depth {
                g.best = place;
                g.depth = depth;
            }
        }
        if !found {
            groups.push(Group { root, best: place, depth, used: false });
        }
    }
    let mut out = had;
    if groups.is_empty() {
        return Ok([EMPTY; 5]);
    }
    // a slot keeps its root
    for slot in out.iter_mut().filter(|s| **s != EMPTY) {
        let (r, _) = root(grid, *slot);
        let mut found = false;
        for g in groups.iter_mut().filter(|g| g.root == r) {
            *slot = g.best;
            g.used = true;
            found = true;
        }
        if !found {
            *slot = EMPTY;
        }
    }
    // a root with no slot goes to the one its root entry names, when that is empty
    for g in groups.iter_mut().filter(|g| !g.used && (g.best[0] as u8 as usize) < grid.nodes.len()) {
        let entry = resolve(grid, rolls, g.root)?.ok_or("a group root that names no entry")?;
        let at = usize::try_from(entry.slot).ok().filter(|&s| s < 5).ok_or_else(|| format!("slot {}", entry.slot))?;
        if out[at] == EMPTY {
            out[at] = g.best;
            g.used = true;
        }
    }
    // then the empty slots take the remaining roots in order
    for slot in out.iter_mut().filter(|s| **s == EMPTY) {
        if let Some(g) = groups.iter_mut().find(|g| !g.used) {
            *slot = g.best;
            g.used = true;
        }
    }
    Ok(out)
}

/// The ids the slots name, as the character build reads them (00288500 with 00285fd0; -1 where
/// a slot names no entry).
pub fn ids(grid: &Grid, rolls: &[u8; 8], slots: &[Place; 5]) -> [i8; 5] {
    slots.map(|p| resolve(grid, rolls, p).ok().flatten().map_or(-1, |e| e.id))
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::gear::grids;

    /// Grid 888 (Nightstalker): the options of the active steps, each with the ability it is for.
    #[test]
    fn options_name_their_ability() {
        let grid = &grids()[888];
        let mut bytes = [0u8; 36];
        assert_eq!(options(grid, &bytes, &[0; 8]).unwrap(), vec![]);
        (bytes[2], bytes[3], bytes[1]) = (1, 1, 1);
        assert_eq!(options(grid, &bytes, &[0; 8]).unwrap(), vec![(0x6669df9f, 13), (0x863afaa0, 2), (0x9118dea8, 8)]);
        // an exotic's: 234 grids have some, the subclasses' nine among them
        assert_eq!(grids().iter().filter(|g| g.nodes.iter().any(|n| !n.options.is_empty())).count(), 234);
    }

    /// The cases tests/replay/verify_backend_slots.py ran through the original 00284290
    /// (D1_SLOTS_REPLAY: a directory with cases.json; results.json is written there).
    #[test]
    #[ignore]
    fn replay_cases() {
        /// a node as the tag has it: steps, roll byte index, variants of each step, and the slot
        /// entries (id, slot, node, step, entry) of each step's variants
        #[derive(serde::Deserialize)]
        struct Node {
            steps: usize,
            roll: Option<i8>,
            variants: Vec<i64>,
            slots: Vec<(usize, usize, Vec<(i8, i8, i8, i8, i8)>)>,
        }
        #[derive(serde::Deserialize)]
        struct Case {
            grid: usize,
            /// the grid's nodes as read from its tag: for a real grid they must be what
            /// talent_grids.tsv gives; for a synthetic one (grid usize::MAX) they are the grid
            def: Vec<Node>,
            nodes: Vec<u8>,
            rolls: Vec<u8>,
            had: Vec<Place>,
        }
        let dir = std::path::PathBuf::from(std::env::var("D1_SLOTS_REPLAY").expect("D1_SLOTS_REPLAY"));
        let cases: Vec<Case> = serde_json::from_slice(&std::fs::read(dir.join("cases.json")).unwrap()).unwrap();
        let out: Vec<Option<[Place; 5]>> = cases
            .iter()
            .map(|c| {
                let nodes = c.def.iter().map(|n| GridNode {
                    steps: n.steps,
                    roll: n.roll,
                    flags: 0,
                    variants: n.variants.clone(),
                    gives: Default::default(),
                    costs: Default::default(),
                    options: Default::default(),
                    auto: None,
                    set: None,
                    slots: n.slots.iter().filter(|(_, _, e)| !e.is_empty()).map(|(k, v, e)| {
                        ((*k, *v), e.iter().map(|&(id, slot, a, b, c)| SlotEntry { id, slot, refers: [a, b, c] }).collect())
                    }).collect(),
                });
                let synthetic = Grid { hash: 0, nodes: nodes.collect(), choices: 0, rolls: vec![], progression: -1 };
                let grid = if c.grid == usize::MAX { &synthetic } else { &grids()[c.grid] };
                if c.grid != usize::MAX && c.def.len() > 0 {
                    // the table's grid is the tag's (only real grids whose entries name anything have
                    // slots in the table, so compare where the tag has any)
                    for (a, b) in grid.nodes.iter().zip(&synthetic.nodes) {
                        assert_eq!((a.steps, a.roll, &a.variants, &a.slots), (b.steps, b.roll, &b.variants, &b.slots), "grid {}", c.grid);
                    }
                    assert_eq!(grid.nodes.len(), synthetic.nodes.len());
                }
                let had: [Place; 5] = c.had.clone().try_into().unwrap();
                slots(grid, &c.nodes.clone().try_into().unwrap(), &c.rolls.clone().try_into().unwrap(), had).ok()
            })
            .collect();
        std::fs::write(dir.join("results.json"), serde_json::to_vec(&out).unwrap()).unwrap();
    }

    #[test]
    fn subclass_grids_fill_their_slots() {
        // every grid with slot entries: all nodes off gives empty slots; every node at its last
        // step gives five filled slots, each a place whose entry has an id
        let with: Vec<&Grid> = grids().iter().filter(|g| g.nodes.iter().any(|n| !n.slots.is_empty())).collect();
        assert_eq!(with.len(), 9);
        for g in with {
            assert_eq!(slots(g, &[0; 36], &[0; 8], [EMPTY; 5]).unwrap(), [EMPTY; 5]);
            let mut bytes = [0u8; 36];
            for (n, node) in g.nodes.iter().enumerate() {
                bytes[n] = node.steps as u8;
            }
            let full = slots(g, &bytes, &[0; 8], [EMPTY; 5]).unwrap();
            for p in full {
                let e = resolve(g, &[0; 8], p).unwrap().expect("a filled slot");
                assert_ne!(e.id, -1);
            }
        }
    }
}
