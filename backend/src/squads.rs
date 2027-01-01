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
    /// (group, objective index) -> the names of its list that no task has: (hash, place in the list)
    unused: HashMap<(u32, u16), Vec<(u32, i64)>>,
    /// (group, actor row index) -> the squad it is a member of (its index) and the cell it fills
    actors: HashMap<(u32, u16), (u16, usize)>,
    /// (group, objective index) -> per task, the areas it sends its squads to: lowest corner, highest corner
    stations: HashMap<(u32, u16), Vec<Vec<[f32; 6]>>>,
    /// (group, squad index) -> where its members come into being
    spawns: HashMap<(u32, u16), Vec<[f32; 3]>>,
    /// (group, squad index) -> the objective and the task the original gave it (-1 none)
    recorded: HashMap<(u32, u16), (i32, i64)>,
}

/// `x y z;x y z`: what the station tables write.
fn places<const N: usize>(text: &str) -> Vec<[f32; N]> {
    let one = |p: &str| p.split(' ').map(|v| v.parse().expect("a number")).collect::<Vec<f32>>().try_into().expect("a place");
    text.split(';').filter(|p| *p != "-").map(one).collect()
}

fn hex(s: &str) -> u32 {
    u32::from_str_radix(s.trim_start_matches("0x"), 16).unwrap_or_else(|_| panic!("not a hash: {s}"))
}

fn tables() -> &'static Tables {
    static T: OnceLock<Tables> = OnceLock::new();
    T.get_or_init(|| {
        let rows = |text: &'static str| text.lines().filter(|l| l.starts_with("0x")).map(|l| l.split('\t').collect::<Vec<_>>());
        let mut cells = HashMap::new();
        let mut actors = HashMap::new();
        for f in rows(include_str!("../../analysis/ps4-0133/worlds/squads.tsv")) {
            let n: usize = f[3].parse().expect("cells");
            let c = cells.entry((hex(f[0]), f[1].parse().expect("index"))).or_insert(0);
            *c = n.max(*c);
            for (cell, actor) in f[9].split(' ').filter_map(|a| a.split_once(':')) {
                actors.insert((hex(f[0]), actor.parse().expect("actor")), (f[1].parse().expect("index"), cell.parse().expect("cell")));
            }
        }
        let (mut objectives, mut unused) = (HashMap::new(), HashMap::new());
        for f in rows(include_str!("../../analysis/ps4-0133/worlds/objectives.tsv")) {
            let names = |f: &str| f.split(' ').filter_map(|t| t.split_once(':')).map(|(n, i)| (hex(n), i.parse().expect("influencer"))).collect();
            let row = (hex(f[0]), f[1].parse().expect("index"));
            objectives.insert(row, names(f[2]));
            unused.insert(row, names(f[3]));
        }
        let mut stations: HashMap<_, Vec<_>> = HashMap::new();
        for f in rows(include_str!("../../analysis/ps4-0133/worlds/stations.tsv")) {
            stations.entry((hex(f[0]), f[1].parse().expect("index"))).or_default().push(places(f[3]));
        }
        let spawns = rows(include_str!("../../analysis/ps4-0133/worlds/spawns.tsv"))
            .map(|f| ((hex(f[0]), f[1].parse().expect("index")), places(f[2])))
            .collect();
        let recorded = rows(include_str!("../../third_party/p3n1cillin__d1reimagined-source/ps4/fixtures/56578/scripts/known-orders.tsv"))
            .map(|f| ((hex(f[0]), f[1].parse().expect("index")), (f[2].parse().expect("objective"), f[3].parse().expect("task"))))
            .collect();
        Tables { cells, objectives, unused, actors, stations, spawns, recorded }
    })
}

/// How many member cells a squad's definition has; None when the packages have no such squad.
pub fn cells(squad: RowKey) -> Option<usize> {
    tables().cells.get(&(squad.group, squad.index)).copied()
}

/// The squad a named member (an actor row, kind 2) belongs to, and its cell there.
pub fn member(actor: RowKey) -> Option<(RowKey, usize)> {
    let (squad, cell) = *tables().actors.get(&(actor.group, actor.index)).filter(|_| actor.kind == kind::ACTOR)?;
    Some((RowKey { group: actor.group, kind: kind::SQUAD, index: squad }, cell))
}

/// A squad's named members: (actor row, cell).
pub fn members(squad: RowKey) -> Vec<(RowKey, usize)> {
    let of = tables().actors.iter().filter(|((g, _), (s, _))| (*g, *s) == (squad.group, squad.index));
    of.map(|((group, index), (_, cell))| (RowKey { group: *group, kind: kind::ACTOR, index: *index }, *cell)).collect()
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
    let h = crate::script::hash_of(name);
    let tasks = tables().objectives.get(&(objective.group, objective.index))?;
    tasks.iter().position(|(n, _)| *n == h).map(|i| (i as i64, tasks[i].1))
}

/// An objective's task by its index: the same two numbers.
pub fn task_at(objective: RowKey, index: usize) -> Option<(i64, i64)> {
    tables().objectives.get(&(objective.group, objective.index))?.get(index).map(|t| (index as i64, t.1))
}

/// The task a squad's own name says: `sq_base_legionary_c` is made for the task `base_legionary` of its group's
/// objective, `sq_fallen_garage_exit` for `garage_exit`. Tasks are known by the hash of their name only, so a match
/// is a 32-bit hash found by the squad's name or by an ending of it (of two words or more, with or without its
/// number or letter), the longest first; `objective_name` gives the row name of an objective of the group, since a phase's
/// squads (`<phase>.sq_x`) belong to the phase's own objectives. None where no objective or more than one has such
/// a task (variants of one: `obj_moonbay_tank` and `obj_moonbay_tank_alt`).
///
/// This is an inference from names, checked where scripts name the objective themselves (the raids' 631 squads):
/// right for all 40 squads it answers for (audit.rs).
pub fn task_by_name(squad: RowKey, name: &str, objective_name: impl Fn(RowKey) -> Option<String>) -> Option<(RowKey, String)> {
    let (phase, own) = name.rsplit_once('.').map_or(("", name), |(p, n)| (p, n));
    let mut words: Vec<String> = own.split(['_', '[', ']']).filter(|w| !w.is_empty()).map(String::from).collect();
    if words.first().is_some_and(|w| w == "sq") {
        words.remove(0);
    }
    let number = |w: &str| w.bytes().all(|b| b.is_ascii_digit());
    // `phalanx_ring_squad01` is `phalanx_ring01`
    if let Some(at) = words.iter().rposition(|w| !number(w)).filter(|at| *at > 0) {
        let n = words[at].strip_prefix("squads").or(words[at].strip_prefix("squad")).filter(|n| number(n)).map(String::from);
        if let Some(n) = n {
            words.remove(at);
            words[at - 1].push_str(&n);
        }
    }
    let mut objectives: Vec<(RowKey, &Vec<(u32, i64)>)> = tables()
        .objectives
        .iter()
        .filter(|((g, _), _)| *g == squad.group)
        .map(|((group, index), tasks)| (RowKey { group: *group, kind: kind::OBJECTIVE, index: *index }, tasks))
        .filter(|(o, _)| phase.is_empty() || objective_name(*o).is_some_and(|n| n.rsplit_once('.').is_some_and(|(p, _)| p == phase)))
        .collect();
    objectives.sort_by_key(|(o, _)| *o);
    for from in 0..words.len() {
        let rest = &words[from..];
        if from > 0 && rest.iter().filter(|w| w.len() > 1 && !number(w)).count() < 2 {
            break;
        }
        let whole = rest.join("_");
        let bare = whole.trim_end_matches(|c: char| c.is_ascii_digit()).trim_end_matches('_').to_string();
        // `base_legionary_c`: one of several of a kind
        let unlettered = |s: &str| s.rsplit_once('_').filter(|(_, l)| l.len() == 1 && l.bytes().all(|b| b.is_ascii_lowercase())).map(|(n, _)| n.to_string());
        let kinds = [unlettered(&whole), unlettered(&bare)];
        for task in [whole, bare].into_iter().chain(kinds.into_iter().flatten()) {
            if task.is_empty() || (from > 0 && !task.contains('_')) {
                continue;
            }
            let h = crate::script::fnv1(&task);
            let mut with = objectives.iter().filter(|(_, tasks)| tasks.iter().any(|(n, _)| *n == h));
            match (with.next(), with.next()) {
                (Some((o, _)), None) => return Some((*o, task)),
                (Some(_), Some(_)) => return None,
                _ => {}
            }
        }
    }
    None
}

/// The task of `objective` that the words of a squad's name make, taken in their order and any left out:
/// `sq_acolytes_right_hall_initial` has `right_hall` in it, `sq_ogre_left` has `ogres` (one word more or less an s).
/// The most words win. None where two tasks have as many.
pub fn task_in_name(name: &str, objective: RowKey) -> Option<(i64, i64)> {
    let own = name.rsplit_once('.').map_or(name, |(_, n)| n);
    let words: Vec<&str> = own.split(['_', '[', ']']).filter(|w| !w.is_empty() && *w != "sq").collect();
    let tasks = tables().objectives.get(&(objective.group, objective.index))?;
    if words.is_empty() || words.len() > 10 {
        return None;
    }
    let mut best: (u32, Vec<usize>) = (0, Vec::new());
    for set in 1u32..1 << words.len() {
        let n = set.count_ones();
        let of: Vec<&str> = words.iter().enumerate().filter(|(i, _)| set >> i & 1 == 1).map(|(_, w)| *w).collect();
        // a number or a letter alone says nothing
        if n < best.0 || of.iter().all(|w| w.len() < 2 || w.bytes().all(|b| b.is_ascii_digit())) {
            continue;
        }
        let whole = of.join("_");
        let forms = [Some(whole.clone()), Some(format!("{whole}s")), whole.strip_suffix('s').map(String::from)];
        for h in forms.iter().flatten().map(|f| crate::script::fnv1(f)) {
            if let Some(i) = tasks.iter().position(|(t, _)| *t == h) {
                if n > best.0 {
                    best = (n, Vec::new());
                }
                if !best.1.contains(&i) {
                    best.1.push(i);
                }
            }
        }
    }
    match best.1[..] {
        [i] => task_at(objective, i),
        _ => None,
    }
}

/// How far (squared) `squad` comes into being from the areas of a task, and how much ground those have. None without
/// a spawn point (a squad can have a rule instead) or without areas.
fn away(squad: RowKey, objective: RowKey, task: usize) -> Option<(f32, f32)> {
    let t = tables();
    let from = t.spawns.get(&(squad.group, squad.index))?;
    let areas = t.stations.get(&(objective.group, objective.index))?.get(task)?;
    let between = |p: &[f32; 3], a: &[f32; 6]| (0..3).map(|i| (a[i] - p[i]).max(p[i] - a[i + 3]).max(0.0).powi(2)).sum::<f32>();
    let d = from.iter().flat_map(|p| areas.iter().map(|a| between(p, a))).min_by(f32::total_cmp)?;
    Some((d, areas.iter().map(|a| (a[3] - a[0]) * (a[4] - a[1])).sum()))
}

/// Whether a squad's definition has spawn points (it can have a rule instead).
#[cfg(test)]
pub fn recorded_all() -> Vec<RowKey> {
    tables().recorded.keys().map(|&(group, index)| RowKey { group, kind: crate::sensor::kind::SQUAD, index }).collect()
}

#[cfg(test)]
pub fn has_spawn_point(squad: RowKey) -> bool {
    tables().spawns.contains_key(&(squad.group, squad.index))
}

/// The objective and the task (none: -1) the original gave this squad: D1 Reimagined's table of 3,224 of them, 2,309 read from
/// captures of the live servers. None too for the few it placed without an objective.
pub fn recorded(squad: RowKey) -> Option<(RowKey, i64)> {
    let &(index, task) = tables().recorded.get(&(squad.group, squad.index))?;
    let objective = RowKey { group: squad.group, kind: crate::sensor::kind::OBJECTIVE, index: index.try_into().ok()? };
    (task < 0 || task_at(objective, task as usize).is_some()).then_some((objective, task))
}

/// The task for a squad that nobody and nothing gives one: the nearest to where it comes into being, if that is outside
/// all of them (squares of 1 m are inside). Of tasks equally near, the one with the least ground, then the first.
///
/// Without a task a squad has no firing area, and members may never leave the place they were made in. Those places are
/// often closets behind a curtain that lets no shot in: Crota's End's `sq_acolytes_center` stood in one for good, and
/// kept the spawn point taken from the Swordbearer, who comes from the same one. It is a guess: where scripts name the
/// task, the nearest is theirs in 28 of 100 (audit.rs), so everything else goes before it.
pub fn task_by_place(squad: RowKey, objective: RowKey) -> Option<(i64, i64)> {
    let tasks = tables().objectives.get(&(objective.group, objective.index))?.len();
    let near = (0..tasks).filter_map(|i| away(squad, objective, i).map(|(d, ground)| (i, d, ground)));
    let (i, d, _) = near.min_by(|a, b| a.1.total_cmp(&b.1).then(a.2.total_cmp(&b.2)))?;
    task_at(objective, i).filter(|_| d > 1.0)
}

/// The task of `objective` that has the squad's whole name, with or without its number.
pub fn task_of_its_name(name: &str, objective: RowKey) -> Option<(i64, i64)> {
    let own = name.rsplit_once('.').map_or(name, |(_, n)| n);
    let own = own.strip_prefix("sq_").unwrap_or(own);
    let bare = own.trim_end_matches(|c: char| c.is_ascii_digit());
    [own, bare, bare.trim_end_matches('_')].into_iter().find_map(|n| task(objective, n))
}

/// The task a script means by the hash of a name (`set_task("0x9375DEA0")`).
///
/// D1 Reimagined's scripts got many of these hashes from a task's index, as the name at index + 1 of the objective's
/// list. That is the task's name only as long as every name before it has a task; past an unused one it is the name of
/// the task before, or of none: their `sq_gate02_sniper02` is told `gate02_sniper01`. The other hashes are the task's own.
/// So, for a squad not yet placed (`first`): the task with the squad's own name; else, of the two readings, the one
/// nearer to where it comes into being. A hash that no task has can only be the first kind.
///
/// Checked (the 45 where the readings differ and a task has the squad's name): 32 are of the first kind, 10 of the
/// second, 3 neither. Of the 44 hashes without a task, 42 lead within 20 m of the squad's spawn point.
pub fn task_meant(squad: RowKey, name: &str, objective: RowKey, said: &str, first: bool) -> Option<(i64, i64)> {
    let written = task(objective, said);
    if !said.starts_with("0x") {
        return written;
    }
    if let Some(own) = task_of_its_name(name, objective).filter(|_| first) {
        return Some(own);
    }
    let t = tables();
    let row = (objective.group, objective.index);
    let h = crate::script::hash_of(said);
    let place = t.objectives.get(&row)?.iter().chain(t.unused.get(&row)?).find(|(n, _)| *n == h)?.1;
    let by_index = usize::try_from(place - 1).ok().and_then(|i| task_at(objective, i));
    match (written, by_index) {
        (Some(w), Some(i)) if first && w != i => {
            let d = |t: (i64, i64)| away(squad, objective, t.0 as usize).map(|(d, _)| d.sqrt());
            Some(if d(w).zip(d(i)).is_some_and(|(w, i)| i + 1.0 < w) { i } else { w })
        }
        (w, i) => w.or(i),
    }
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
    /// the cells whose body a named member's own row makes, a bit each: the squad asks for nobody there, or a
    /// second body would come (a member with a row is not counted among the living, `00103f70`)
    pub own: u8,
    /// how it comes (`members::PLACED`, `LET_GO`, `CARRIED`): `+0x75`
    pub mode: u8,
    /// it asks for nobody
    pub none: Option<NoBodies>,
}

/// Why a squad with a generation asks for no bodies.
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum NoBodies {
    /// only named members of it were placed
    NotPlaced,
    /// put away: its bodies deleted, or killed (`+0x74` 0 and 1, which a new generation carries out: `00103b80`;
    /// members with a row of their own are left to that row, `0017a670`, `0017a3f0`)
    Removed,
    Killed,
}

impl Squad {
    /// Bodies wanted in each of the squad's `cells` cells.
    pub fn wanted(&self, cells: usize) -> Vec<i16> {
        let mut w = match &self.counts {
            Some(c) => c.clone(),
            None => vec![1; cells],
        };
        w.truncate(MAX_CELLS);
        for (i, n) in w.iter_mut().enumerate() {
            if self.none.is_some() || self.own >> i & 1 == 1 {
                *n = 0;
            }
        }
        w
    }

    /// The row's A value (`0x8080071E`, 124 bytes; every member optional, all sent): `+0x00` the objective,
    /// `+0x08`, `+0x50`, `+0x58` no row, `+0x10` no temperaments, `+0x2C` the cells and `+0x30` a count for
    /// each, `+0x44` the generation, `+0x48`, `+0x4C`, `+0x78` the empty hash, `+0x68` the task's influencer
    /// and `+0x6C` the task (-1 none), `+0x74` -1 (keep the members there are), `+0x75` how they come (0 and 2 make
    /// them, 1 and 3 do not, `00102c10`).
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
            b[0x74] = match self.none {
                Some(NoBodies::Removed) => 0,
                Some(NoBodies::Killed) => 1,
                _ => 0xFF,
            };
            b[0x75] = self.mode;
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

    /// Members in the squad's firing area, once the client runs a generation (`Sense::in_area`).
    pub fn in_area(&self) -> Option<i64> {
        self.in_area.filter(|_| self.generation > 0)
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

/// A squad's dead by cell, from its senses (`0x80800357`: `+0x00` the generation, `+0x1C` the tally, which the
/// client counts up as a body of the cell dies and starts again with a new generation).
///
/// A named member that has no row of its own from the host is its cell's body: the squad makes it like any
/// other, and its death is in the cell's tally (one with a row is known by that row, members.rs). Seen in the Breach: `sq_fallen_bouncedown_c`, whose only cell is
/// the named `vandal_blade`, was killed and sensed 1 dead.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Tally {
    generation: i64,
    dead: Vec<i64>,
}

impl Tally {
    pub fn sense(&mut self, image: &Value) {
        let Value::Struct(f) = image else { return };
        if let Some(g) = f.first().cloned().flatten().map(|v| v.int()).filter(|g| *g != self.generation) {
            *self = Tally { generation: g, dead: Vec::new() };
        }
        if let Some(Value::Struct(c)) = f.get(10).cloned().flatten() {
            if let Some(Value::Array(a)) | Some(Value::Struct(a)) = c.get(1).cloned().flatten() {
                self.dead = a.iter().map(|v| v.as_ref().map_or(0, Value::int)).collect();
            }
        }
    }

    /// Whether the bodies `squad` wants in `cell` are still to be killed; None while the client does not run the
    /// squad's present generation.
    pub fn cell_alive(&self, squad: &Squad, cells: usize, cell: usize) -> Option<bool> {
        let wanted = *squad.wanted(cells).get(cell)? as i64;
        (squad.generation > 0 && self.generation == squad.generation).then(|| self.dead.get(cell).copied().unwrap_or(0) < wanted)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const HANGAR: u32 = 0x062D_D95D;
    fn squad(group: u32, index: u16) -> RowKey {
        RowKey { group, kind: kind::SQUAD, index }
    }

    /// The original's orders are of squads and tasks that the packages have; 133 of them are to have no objective.
    #[test]
    fn the_recorded_orders_exist() {
        let all = recorded_all();
        let with: Vec<_> = all.iter().filter_map(|k| Some((k, recorded(*k)?))).collect();
        assert_eq!((all.len(), with.len()), (3224, 3091));
        assert!(with.iter().all(|(k, _)| cells(**k).is_some()));
        assert_eq!(recorded(squad(0xD7F6_8DA0, 34)), Some((RowKey { group: 0xD7F6_8DA0, kind: kind::OBJECTIVE, index: 35 }, 1)));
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
    fn a_named_member_dies_with_its_cell() {
        // the Breach's bouncedown_c is one named Vandal, row 25
        let actor = RowKey { group: 0xFC0E_45A3, kind: kind::ACTOR, index: 25 };
        assert_eq!(member(actor), Some((squad(0xFC0E_45A3, 24), 0)));
        assert_eq!(members(squad(0xFC0E_45A3, 24)), [(actor, 0)]);
        assert_eq!(member(squad(0xFC0E_45A3, 25)), None, "not an actor row");

        let sense = |generation: Option<i64>, dead: Option<[i64; 2]>| {
            let mut f: Vec<Option<Value>> = vec![None; 11];
            f[0] = generation.map(Value::Int);
            f[10] = dead.map(|d| Value::Struct(vec![Some(Value::Int(2)), Some(Value::Array(d.iter().map(|n| Some(Value::Int(*n))).collect()))]));
            Value::Struct(f)
        };
        let s = Squad { generation: 1, counts: Some(vec![2, 1]), ..Squad::default() };
        let mut t = Tally::default();
        assert_eq!(t.cell_alive(&s, 2, 0), None, "never sensed");
        t.sense(&sense(Some(1), None));
        assert_eq!((t.cell_alive(&s, 2, 0), t.cell_alive(&s, 2, 1)), (Some(true), Some(true)));
        t.sense(&sense(None, Some([1, 1])));
        assert_eq!((t.cell_alive(&s, 2, 0), t.cell_alive(&s, 2, 1)), (Some(true), Some(false)), "one of two; all of one");
        t.sense(&sense(None, None));
        assert_eq!(t.cell_alive(&s, 2, 1), Some(false), "what a sense leaves out stands");
        // brought back
        let again = Squad { generation: 2, ..s };
        assert_eq!(t.cell_alive(&again, 2, 1), None);
        t.sense(&sense(Some(2), None));
        assert_eq!(t.cell_alive(&again, 2, 1), Some(true));
    }

    #[test]
    fn a_squads_name_says_its_task() {
        let find = |g, i, name: &str| task_by_name(squad(g, i), name, |_| None).map(|(o, t)| (o.index, t));
        // an ending of the name; the name but its number or letter
        assert_eq!(find(0xFC0E_45A3, 0, "sq_fallen_garage_exit"), Some((20, "garage_exit".to_string())));
        assert_eq!(find(0xFC0E_45A3, 0, "sq_garage_exit_b2"), Some((20, "garage_exit".to_string())));
        assert_eq!(find(0xFC0E_45A3, 0, "garage_exit_squad02"), Some((20, "garage_exit".to_string())));
        assert_eq!(find(0xFC0E_45A3, 0, "sq_garage_exit_b"), Some((20, "garage_exit".to_string())));
        assert_eq!(find(0x9243_DFFB, 0, "sq_fallen_m0_sniper"), None, "one word of a longer name says little");
        assert_eq!(find(0xFC0E_45A3, 0, "sq_no_such_place"), None);
        // a phase's squad has no objective of that phase here
        assert_eq!(find(0xFC0E_45A3, 0, "some_phase.sq_fallen_garage_exit"), None);
    }

    #[test]
    fn a_placed_squad_asks_for_a_body_in_each_cell() {
        let o = only_objective(HANGAR).unwrap();
        let s = Squad { generation: 1, objective: Some(o), task: task(o, "initial_room"), ..Squad::default() };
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
    fn a_member_with_its_own_row_leaves_its_cell_empty() {
        let s = Squad { generation: 1, own: 0b10, mode: crate::members::CARRIED, ..Squad::default() };
        let f = sent(&s, 3);
        assert_eq!(counts(&f), [1, 0, 1]);
        assert_eq!((f[15].as_ref().unwrap().int(), f[16].as_ref().unwrap().int()), (-1, 3), "a carrier has it");
        // the dead of the cell are the member's own row's
        let mut l = Life::default();
        l.sense(Sense { generation: Some(1), in_area: None, dead: Some(1) });
        assert_eq!(l.of(&s, 3), Some(1));
        for (none, with) in [(NoBodies::Removed, 0), (NoBodies::Killed, 1), (NoBodies::NotPlaced, -1)] {
            let f = sent(&Squad { none: Some(none), ..s.clone() }, 3);
            assert_eq!((counts(&f), f[15].as_ref().unwrap().int()), (vec![0, 0, 0], with), "{none:?}");
        }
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
    fn a_task_is_told_by_name_by_hash_and_by_place() {
        // Crota's hall: a name's words, one with an s more, and no word of one
        let crota = |kind, index| RowKey { group: 0xcbf2_26c5, kind, index };
        let (assault, enraged) = (crota(kind::OBJECTIVE, 4), crota(kind::OBJECTIVE, 8));
        assert_eq!(task_in_name("sq_acolytes_right_hall_initial", assault), task(assault, "right_hall"));
        assert_eq!(task_in_name("sq_ogre_left", enraged), task(enraged, "ogres"));
        assert_eq!(task_in_name("sq_acolytes_center", assault), None);
        // that one is made in a closet under the platform
        assert_eq!(task_by_place(crota(kind::SQUAD, 18), assault), task(assault, "center_fallback"));
        assert_eq!(task_by_place(crota(kind::SQUAD, 9), assault), None, "Crota comes by a rule: no spawn point");
        // Northern Tides: the script's hash is the name before the squad's own
        let tides = RowKey { group: 0x0b22_07ec, kind: kind::OBJECTIVE, index: 0 };
        let sniper = RowKey { group: tides.group, kind: kind::SQUAD, index: 0 };
        let own = task(tides, "gate02_sniper02");
        assert!(own.is_some() && task(tides, "0xEF2A3799") == task(tides, "gate02_sniper01"));
        assert_eq!(task_meant(sniper, "sq_gate02_sniper02", tides, "0xEF2A3799", true), own);
        assert_eq!(task_meant(sniper, "sq_gate02_sniper02", tides, "gate02_sniper01", true), task(tides, "gate02_sniper01"), "a plain name is one");
    }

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
