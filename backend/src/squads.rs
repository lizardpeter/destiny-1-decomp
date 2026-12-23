//! Squads: what a placed squad's row says, and what the client's sense of it means.
//!
//! The client makes a squad's members itself. Each frame `00102c10` takes, per member cell, the count the
//! host's row asks for (`+0x2C` cells, `+0x30` one i16 each; `00104990` copies them into the component)
//! less the members already made and those alive, and spawns the rest. With no cells in the row it copies
//! nothing and a squad that was never given a count stays empty, so the host has to fill every cell.
//!
//! The cells are the squad definition's (`analysis/ps4-0133/worlds/squads.tsv`, tools/packages/squads.py):
//! one body each, unless the mission's script gives its own counts. That is what the live host sent for A
//! Guardian Rises' hangar (D1 Reimagined's capture: `sq_m0_fallen_init` [1, 1]; [3] and [1, 2] for the two
//! squads whose script counts them). A cell's loadout list is not a count: `001793c0` picks one of it by weight.
//!
//! A squad names its AI objective (a kind-3 row) and, of that, a task (`objectives.tsv`): the client gives a
//! task's squads the place they fight in. Without one they stay where they spawned.
use std::collections::HashMap;
use std::sync::OnceLock;

use crate::invest::{self, Value};
use crate::sensor::{kind, none_ref, RowKey, NONE_HASH, SQUAD_TYPE};

pub const OBJECTIVE_TYPE: &str = "0x808004fa";
/// The most cells a row's count list takes here (the largest definition has 8).
pub const MAX_CELLS: usize = 8;

struct Tables {
    /// (group, squad index) -> member cells. Two groups are loaded as tags that disagree about four squads:
    /// the larger count stands, since the client reads only as many as its own definition has.
    cells: HashMap<(u32, u16), usize>,
    /// (group, objective index) -> its tasks: (name hash, influencer)
    objectives: HashMap<(u32, u16), Vec<(u32, i64)>>,
}

fn hex(s: &str) -> u32 {
    u32::from_str_radix(s.trim_start_matches("0x"), 16).unwrap_or_else(|_| panic!("not a hash: {s}"))
}

fn tables() -> &'static Tables {
    static T: OnceLock<Tables> = OnceLock::new();
    T.get_or_init(|| {
        let rows = |text: &'static str| text.lines().filter(|l| l.starts_with("0x")).map(|l| l.split('\t').collect::<Vec<_>>());
        let mut cells = HashMap::new();
        for f in rows(include_str!("../../analysis/ps4-0133/worlds/squads.tsv")) {
            let n: usize = f[3].parse().expect("cells");
            let c = cells.entry((hex(f[0]), f[1].parse().expect("index"))).or_insert(0);
            *c = n.max(*c);
        }
        let mut objectives = HashMap::new();
        for f in rows(include_str!("../../analysis/ps4-0133/worlds/objectives.tsv")) {
            let tasks = f[2]
                .split(' ')
                .filter_map(|t| t.split_once(':'))
                .map(|(n, i)| (hex(n), i.parse().expect("influencer")))
                .collect();
            objectives.insert((hex(f[0]), f[1].parse().expect("index")), tasks);
        }
        Tables { cells, objectives }
    })
}

/// How many member cells a squad's definition has; None when the packages have no such squad.
pub fn cells(squad: RowKey) -> Option<usize> {
    tables().cells.get(&(squad.group, squad.index)).copied()
}

/// The AI objective of a group that has exactly one: the row its squads name when no script says otherwise
/// (each of A Guardian Rises' three enemy groups has one, and the live host's squads named it).
pub fn only_objective(group: u32) -> Option<RowKey> {
    let mut of = tables().objectives.keys().filter(|(g, _)| *g == group);
    match (of.next(), of.next()) {
        (Some(&(group, index)), None) => Some(RowKey { group, kind: kind::OBJECTIVE, index }),
        _ => None,
    }
}

/// An objective's task by name: (its index, its influencer), the two numbers a squad's row carries.
pub fn task(objective: RowKey, name: &str) -> Option<(i64, i64)> {
    let h = crate::script::fnv1(name);
    let tasks = tables().objectives.get(&(objective.group, objective.index))?;
    tasks.iter().position(|(n, _)| *n == h).map(|i| (i as i64, tasks[i].1))
}

/// An objective row's value as the live host sent it when an area's first squad was placed: 28 zero bytes.
pub fn objective_row() -> Value {
    invest::from_image(OBJECTIVE_TYPE, &[0; 28])
}

/// A squad as the mission's scripts have it.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Squad {
    /// 0 never placed; a new value makes the client start the squad over (`00103b80`)
    pub generation: i64,
    /// bodies per cell, where the script counts them itself
    pub counts: Option<Vec<i16>>,
    pub objective: Option<RowKey>,
    /// (task index, influencer)
    pub task: Option<(i64, i64)>,
}

impl Squad {
    /// Bodies wanted in each of the squad's `cells` cells.
    pub fn wanted(&self, cells: usize) -> Vec<i16> {
        let mut w = match &self.counts {
            Some(c) => c.clone(),
            None => vec![1; cells],
        };
        w.truncate(MAX_CELLS);
        w
    }

    /// The row's A value (`0x8080071E`, 124 bytes; every member optional, all sent): `+0x00` the objective,
    /// `+0x08`, `+0x50`, `+0x58` no row, `+0x10` no temperaments, `+0x2C` the cells and `+0x30` a count for
    /// each, `+0x44` the generation, `+0x48`, `+0x4C`, `+0x78` the empty hash, `+0x68` the task's influencer
    /// and `+0x6C` the task (-1 none), `+0x74` -1 (keep the members there are), `+0x75` 0 (spawn: 1 and 3
    /// do not, `00102c10`).
    ///
    /// A squad that is not placed goes out as the live host's did: its cells at 0 bodies, generation 0,
    /// `+0x48` 0, `+0x60` 1 and `+0x74` 0 (D1 Reimagined's reading of hangar squad 7).
    pub fn value(&self, cells: usize) -> Value {
        let placed = self.generation > 0;
        let mut b = vec![0u8; 124];
        for at in [0x00, 0x08, 0x50, 0x58] {
            none_ref(&mut b, at);
        }
        if let Some(o) = self.objective {
            b[0..4].copy_from_slice(&o.group.to_le_bytes());
            b[4] = o.kind;
            b[6..8].copy_from_slice(&o.index.to_le_bytes());
        }
        let counts = if placed { self.wanted(cells) } else { vec![0; cells.min(MAX_CELLS)] };
        b[0x2C..0x30].copy_from_slice(&(counts.len() as u32).to_le_bytes());
        for (i, n) in counts.iter().enumerate() {
            b[0x30 + 2 * i..0x32 + 2 * i].copy_from_slice(&n.to_le_bytes());
        }
        b[0x44..0x48].copy_from_slice(&(self.generation as u32).to_le_bytes());
        for at in [0x4C, 0x78] {
            b[at..at + 4].copy_from_slice(&(NONE_HASH as u32).to_le_bytes());
        }
        let (task, influencer) = self.task.filter(|_| placed && self.objective.is_some()).unwrap_or((-1, -1));
        b[0x68..0x6C].copy_from_slice(&(influencer as i32).to_le_bytes());
        b[0x6C..0x70].copy_from_slice(&(task as i32).to_le_bytes());
        if placed {
            b[0x48..0x4C].copy_from_slice(&(NONE_HASH as u32).to_le_bytes());
            b[0x74] = 0xFF;
        } else {
            b[0x60..0x64].copy_from_slice(&1u32.to_le_bytes());
        }
        invest::from_image(SQUAD_TYPE, &b)
    }
}

/// What one sense of a squad says (its B image `0x80800357`); a member the image leaves out is None.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Sense {
    /// `+0x00`: the generation the client is running
    pub generation: Option<i64>,
    /// `+0x0C`: members in the squad's firing area (`00105330`), **not** members alive. The component's getter
    /// (`00105230`) sums, over the members, "the last of the squad's areas I arrived in is the squad's present
    /// one" (`00138190`: member `+0x14C` against squad `+0x274`). The squad's objective picks that area out of its
    /// task's (`00173820`, `00105c50`), so a squad given another one senses 0 at once and counts up again as its
    /// members get there. A squad without a task has no area and its members all count.
    pub in_area: Option<i64>,
    /// `+0x1C`: the squad's dead, over its cells (`00102c10` subtracts them from the wanted count, so a member
    /// that is gone and not among them is made again)
    pub dead: Option<i64>,
}

impl Sense {
    pub fn read(image: &Value) -> Option<Sense> {
        let Value::Struct(f) = image else { return None };
        let int = |i: usize| f.get(i).cloned().flatten().map(|v| v.int());
        let dead = match f.get(10).cloned().flatten() {
            Some(Value::Struct(c)) => match c.get(1).cloned().flatten() {
                Some(Value::Array(a)) | Some(Value::Struct(a)) => Some(a.iter().flatten().map(Value::int).sum()),
                _ => Some(0),
            },
            _ => None,
        };
        Some(Sense { generation: int(0), in_area: int(3), dead })
    }
}

/// How many of a squad are alive, from the client's senses of it.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Life {
    generation: i64,
    in_area: Option<i64>,
    dead: i64,
}

impl Life {
    pub fn sense(&mut self, s: Sense) {
        if let Some(g) = s.generation.filter(|g| *g != self.generation) {
            *self = Life { generation: g, ..Life::default() };
        }
        self.in_area = s.in_area.or(self.in_area);
        self.dead = s.dead.unwrap_or(self.dead);
    }

    /// The live count of `squad`, where it is known: the bodies wanted less the dead, once the client runs the
    /// squad's own generation. The client's own rule makes that the count: each frame it makes whoever is wanted,
    /// not dead and not there (`00102c10`), and a member that dies or is deleted is counted dead (`001053f0`).
    /// The sense carries no other living count (`in_area` is not one).
    pub fn of(&self, squad: &Squad, cells: usize) -> Option<i64> {
        let wanted: i64 = squad.wanted(cells).iter().map(|n| *n as i64).sum();
        (squad.generation > 0 && self.generation == squad.generation).then_some((wanted - self.dead).max(0))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const HANGAR: u32 = 0x062D_D95D;
    fn squad(group: u32, index: u16) -> RowKey {
        RowKey { group, kind: kind::SQUAD, index }
    }

    /// The value as it goes out and comes back, by member.
    fn sent(s: &Squad, cells: usize) -> Vec<Option<Value>> {
        let mut w = invest::BitWriter::default();
        invest::encode(&mut w, SQUAD_TYPE, &s.value(cells));
        let bytes = w.finish();
        let mut r = invest::BitReader::new(&bytes);
        let Value::Struct(f) = invest::decode(&mut r, SQUAD_TYPE) else { panic!() };
        assert!(!r.overrun);
        f
    }
    fn counts(f: &[Option<Value>]) -> Vec<i64> {
        let Some(Value::Struct(c)) = &f[3] else { panic!("{:?}", f[3]) };
        let n = c[0].as_ref().unwrap().int() as usize;
        match &c[1] {
            Some(Value::Array(a)) | Some(Value::Struct(a)) => a.iter().take(n).map(|v| v.as_ref().unwrap().int()).collect(),
            _ => Vec::new(),
        }
    }

    #[test]
    fn cells_are_the_ones_the_live_host_sent() {
        // D1 Reimagined's capture: init [1, 1], init_b one, gating three (unplaced), fallen_2 [1, 2]
        for (i, n) in [(5, 2), (6, 1), (7, 3), (11, 1), (12, 2)] {
            assert_eq!(cells(squad(HANGAR, i)), Some(n), "{i}");
        }
        assert_eq!(cells(squad(HANGAR, 4)), None, "an objective");
        // two tags disagree (2 and 1): the larger
        assert_eq!(cells(squad(0x8CC3_1436, 17)), Some(2));
    }

    #[test]
    fn tasks_have_the_live_hosts_numbers() {
        let o = only_objective(HANGAR).unwrap();
        assert_eq!((o.kind, o.index), (kind::OBJECTIVE, 4));
        // sent live for sq_m0_fallen_init_b, _1 and _2 (influencer, task): (2, 1), (6, 7), (7, 5)
        assert_eq!(task(o, "initial_room_b"), Some((1, 2)));
        assert_eq!(task(o, "front"), Some((7, 6)));
        assert_eq!(task(o, "task_1"), Some((5, 7)));
        assert_eq!(task(o, "no such task"), None);
        assert_eq!(only_objective(0x1234), None);
    }

    #[test]
    fn a_placed_squad_asks_for_a_body_in_each_cell() {
        let o = only_objective(HANGAR).unwrap();
        let s = Squad { generation: 1, objective: Some(o), task: task(o, "initial_room"), counts: None };
        let f = sent(&s, 2);
        assert_eq!(counts(&f), [1, 1]);
        let Some(Value::Struct(r)) = &f[0] else { panic!() };
        assert_eq!(r.iter().map(|v| v.as_ref().unwrap().int() as u32).collect::<Vec<_>>(), [HANGAR, 3, 4]);
        assert_eq!(f[5].as_ref().unwrap().int(), 1, "generation");
        assert_eq!((f[12].as_ref().unwrap().int(), f[13].as_ref().unwrap().int()), (1, 0), "influencer, task");
        assert_eq!(f[15].as_ref().unwrap().int(), -1, "keeps its members");
        assert_eq!(f[16].as_ref().unwrap().int(), 0, "spawns");
        // a script's own counts
        assert_eq!(counts(&sent(&Squad { counts: Some(vec![1, 2]), ..s }, 2)), [1, 2]);
    }

    #[test]
    fn a_squad_not_placed_asks_for_nobody() {
        let o = only_objective(HANGAR).unwrap();
        let f = sent(&Squad { objective: Some(o), task: Some((1, 2)), ..Squad::default() }, 3);
        assert_eq!(counts(&f), [0, 0, 0]);
        assert_eq!(f[5].as_ref().unwrap().int(), 0, "generation");
        assert_eq!(f[10].as_ref().unwrap().int(), 1);
        assert_eq!((f[12].as_ref().unwrap().int(), f[13].as_ref().unwrap().int()), (-1, -1), "no task");
        assert_eq!(f[15].as_ref().unwrap().int(), 0);
    }

    #[test]
    fn the_living_are_the_wanted_less_the_dead() {
        let s = Squad { generation: 1, ..Squad::default() };
        let mut l = Life::default();
        assert_eq!(l.of(&s, 3), None, "never sensed");
        assert_eq!(l.of(&Squad::default(), 3), None, "not placed");
        l.sense(Sense { generation: Some(0), in_area: Some(0), dead: Some(0) });
        assert_eq!(l.of(&s, 3), None, "not running yet");
        l.sense(Sense { generation: Some(1), in_area: Some(1), dead: None });
        assert_eq!(l.of(&s, 3), Some(3));
        l.sense(Sense { in_area: Some(3), dead: Some(1), ..Sense::default() });
        assert_eq!(l.of(&s, 3), Some(2));
        l.sense(Sense { in_area: Some(0), dead: Some(3), ..Sense::default() });
        assert_eq!(l.of(&s, 3), Some(0), "killed");
        // brought back: the old dead no longer count
        let again = Squad { generation: 2, ..s };
        assert_eq!(l.of(&again, 3), None);
        l.sense(Sense { generation: Some(2), ..Sense::default() });
        assert_eq!(l.of(&again, 3), Some(3));
    }

    /// The hangar's `sq_m0_fallen_gating` as sensed on 08:05:21 to 08:06:48: its objective gave it another firing
    /// area and the three walked there. Nobody died and nobody went away.
    #[test]
    fn a_squad_on_its_way_to_another_area_is_alive() {
        let s = Squad { generation: 1, ..Squad::default() };
        let mut l = Life::default();
        l.sense(Sense { generation: Some(1), in_area: Some(3), dead: None });
        for n in [0, 1, 2, 3, 2, 3] {
            l.sense(Sense { in_area: Some(n), ..Sense::default() });
            assert_eq!(l.of(&s, 3), Some(3), "{n} in the area");
        }
    }
}
