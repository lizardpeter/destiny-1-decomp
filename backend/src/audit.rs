//! Every mission's scripts run without the game (tests only): how far each one gets, and on what it holds.
//!
//! The world is simulated: the player is ready after a second, walks into each trigger and volume a script asks
//! about (and out of the volume again), uses each object that is there and enabled, sees each placed squad appear
//! and then kills it, and watches each cinematic to its end. It is told only what the
//! host really learns from the client; a native the host has no answer for stays unknown here too. Time is
//! simulated as well (`Lab`): a tick ends when every script thread waits for the next one.
//!
//! `cargo test --release audit -- --ignored --nocapture` prints the tables of docs/mission-scripts.md, "Audit".
//! Each mission runs twice: once as the host would run it, and once with every wait that is still unknown after
//! 10 s taken as met, only to list what else it would need later. The second run says nothing about what works.
//! `D1B_AUDIT_ROWS=<file>` writes the rows the scripts ask about and the squads they place, for tools/packages.
use std::collections::{BTreeMap, BTreeSet, HashMap, HashSet};
use std::path::PathBuf;
use std::sync::{Arc, Condvar, Mutex, OnceLock};
use std::time::Duration;

use crate::script::{self, Command, Mission, ObjectOp, RowNames, Shared, Stage};
use crate::sensor::{kind, RowKey};
use crate::squads::{self, Squad};

/// Simulated ticks (100 ms) until the player is ready, a trigger asked about is entered, a squad is seen alive,
/// a squad is dead, a cinematic is over, and an unknown wait is taken as met in the second run.
const READY: u64 = 10;
const REACH: u64 = 20;
const LEAVE: u64 = 120;
const APPEAR: u64 = 10;
const DIE: u64 = 50;
const FILM: u64 = 50;
const PATIENCE: u64 = 100;
/// A mission in which nothing has happened for this long goes no further (the longest wait written in the
/// scripts is far shorter).
const STUCK: u64 = 9000;

#[derive(Default)]
struct LabState {
    tick: u64,
    threads: usize,
    waiting: usize,
    /// rows the scripts asked about since the last tick
    asked: BTreeSet<RowKey>,
    /// what is unknown and waited on: the first and last tick, and why
    holds: BTreeMap<String, (u64, u64, BTreeSet<String>)>,
    notes: BTreeSet<String>,
    assumed: BTreeSet<String>,
}

struct Lab {
    /// take unknown waits as met
    assume: bool,
    s: Mutex<LabState>,
    turn: Condvar,
    idle: Condvar,
}

impl Stage for Lab {
    fn now(&self) -> Duration {
        script::TICK * self.s.lock().unwrap().tick as u32
    }
    fn tick(&self) {
        let mut s = self.s.lock().unwrap();
        let t = s.tick;
        s.waiting += 1;
        self.idle.notify_one();
        drop(self.turn.wait_while(s, |s| s.tick == t).unwrap());
    }
    fn enter(&self) {
        self.s.lock().unwrap().threads += 1;
    }
    fn leave(&self) {
        self.s.lock().unwrap().threads -= 1;
        self.idle.notify_one();
    }
    fn asked(&self, row: RowKey) {
        self.s.lock().unwrap().asked.insert(row);
    }
    fn holds(&self, on: &str, why: &BTreeSet<String>) -> bool {
        let mut s = self.s.lock().unwrap();
        let t = s.tick;
        let h = s.holds.entry(on.to_string()).or_insert((t, t, why.clone()));
        if h.1 + 1 < t {
            h.0 = t;
        }
        h.1 = t;
        h.2 = why.clone();
        let met = self.assume && t - h.0 >= PATIENCE;
        if met {
            s.assumed.extend(why.iter().cloned());
        }
        met
    }
    fn noted(&self, what: &str) {
        self.s.lock().unwrap().notes.insert(what.to_string());
    }
}

/// How one mission went.
struct Outcome {
    phases: usize,
    phases_begun: usize,
    /// every phase ran and the scripts ended the activity
    completed: bool,
    /// what the waits still unknown at the end wait for
    blocked: BTreeSet<String>,
    /// natives without a known effect, declared rows that do not exist, scripts that stopped
    notes: BTreeSet<String>,
    assumed: BTreeSet<String>,
    seconds: u64,
    commands: Vec<Command>,
    /// every trigger, volume and object the scripts asked about
    asked: BTreeSet<RowKey>,
}

fn run(mission: Arc<Mission>, names: Arc<RowNames>, assume: bool) -> Outcome {
    let lab = Arc::new(Lab { assume, s: Default::default(), turn: Condvar::new(), idle: Condvar::new() });
    let world: Shared = Default::default();
    let phases = mission.phase_names().len();
    script::start_on(mission, names, world.clone(), None, lab.clone());
    let mut due: BTreeMap<u64, Vec<Event>> = BTreeMap::from([(READY, vec![Event::Ready])]);
    let mut placed: HashMap<RowKey, Squad> = HashMap::new();
    let mut commands = Vec::new();
    let mut asked: BTreeSet<RowKey> = BTreeSet::new();
    let mut coming: HashSet<RowKey> = HashSet::new();
    let mut objects: HashMap<RowKey, (bool, bool)> = HashMap::new();
    let mut news = 0;
    let tick = loop {
        // every script thread waits for the next tick
        let mut s = lab.s.lock().unwrap();
        let (g, late) = lab.idle.wait_timeout_while(s, Duration::from_secs(20), |s| s.waiting < s.threads).unwrap();
        assert!(!late.timed_out(), "a script runs without ever waiting");
        s = g;
        let t = s.tick;
        for k in std::mem::take(&mut s.asked) {
            asked.insert(k);
            let there = k.kind != kind::OBJECT || objects.get(&k) == Some(&(true, true)) && crate::sensor::use_is_reported(k);
            if there && coming.insert(k) {
                due.entry(t + REACH).or_default().push(if k.kind == kind::PLAYER_MONITOR { Event::Inside(k, true) } else { Event::Reach(k) });
            }
        }
        let mut w = world.lock().unwrap();
        let new = std::mem::take(&mut w.commands);
        if !new.is_empty() {
            news = t;
        }
        for c in &new {
            match c {
                Command::Cinematic(k) => due.entry(t + FILM).or_default().push(Event::Filmed(*k)),
                Command::Object(k, op) => {
                    let (there, enabled) = objects.entry(*k).or_default();
                    match op {
                        ObjectOp::Create => *there = true,
                        ObjectOp::Destroy => *there = false,
                        ObjectOp::Enable => *enabled = true,
                        ObjectOp::DevicePosition(_) => {}
                    }
                }
                Command::SquadCounts(k, n) => placed.entry(*k).or_default().counts = Some(n.clone()),
                Command::Place(k) | Command::Respawn(k) => {
                    let q = placed.entry(*k).or_default();
                    let before = q.generation;
                    // as the host does (ah.rs, script_tick)
                    if matches!(c, Command::Place(_)) {
                        q.generation = q.generation.max(1);
                    } else if q.generation > 0 {
                        q.generation += 1;
                    }
                    if let Some(cells) = squads::cells(*k).filter(|_| q.generation != before) {
                        let n = q.wanted(cells).iter().map(|n| *n as i64).sum();
                        due.entry(t + APPEAR).or_default().push(Event::Alive(*k, n));
                        due.entry(t + DIE).or_default().push(Event::Alive(*k, 0));
                    }
                }
                _ => {}
            }
        }
        commands.extend(new);
        for e in due.remove(&t).unwrap_or_default() {
            news = t;
            match e {
                Event::Ready => w.ready = true,
                Event::Reach(k) => {
                    if k.kind == kind::OBJECT { &mut w.used } else { &mut w.triggered }.insert(k);
                }
                Event::Inside(k, inside) => {
                    w.monitors.insert(k, (inside, inside as i64));
                    if inside {
                        due.entry(t + LEAVE).or_default().push(Event::Inside(k, false));
                    } else {
                        coming.remove(&k);
                    }
                }
                Event::Alive(k, n) => {
                    w.squad_alive.insert(k, n);
                    w.members_alive.extend(squads::members(k).into_iter().map(|(m, _)| (m, n > 0)));
                }
                Event::Filmed(k) => {
                    w.cinematics_done.insert(k);
                }
            }
        }
        if w.finished || t > news + STUCK {
            w.stop = true;
            break t;
        }
        drop(w);
        s.tick += 1;
        s.waiting = 0;
        lab.turn.notify_all();
    };
    let mut s = lab.s.lock().unwrap();
    let mut blocked: BTreeSet<String> = s.holds.values().filter(|h| h.1 + 2 >= tick).flat_map(|h| h.2.iter().cloned()).collect();
    // an object asked about that nobody can use
    if !commands.iter().any(|c| matches!(c, Command::EndGame(_))) {
        let shut = asked.iter().filter(|k| k.kind == kind::OBJECT && objects.get(k) != Some(&(true, true)));
        blocked.extend(shut.map(|_| "an interactable the script never creates or enables".to_string()));
    }
    let (notes, assumed) = (s.notes.clone(), s.assumed.clone());
    // the woken scripts see the stop and end
    s.tick += 1;
    s.waiting = 0;
    lab.turn.notify_all();
    drop(s);
    let phases_begun = commands.iter().filter(|c| matches!(c, Command::Phase(..))).count();
    let completed = commands.iter().any(|c| matches!(c, Command::EndGame(_))) && !notes.iter().any(|n| n.starts_with("stopped: "));
    Outcome { phases, phases_begun, completed, blocked, notes, assumed, seconds: tick / 10, commands, asked }
}

enum Event {
    Ready,
    /// a trigger entered, an object used
    Reach(RowKey),
    Inside(RowKey, bool),
    Alive(RowKey, i64),
    Filmed(RowKey),
}

fn worlds() -> Vec<String> {
    let base = PathBuf::from(concat!(env!("CARGO_MANIFEST_DIR"), "/../third_party/p3n1cillin__d1reimagined-source/ps4/scripts/56578"));
    let mut v: Vec<String> = std::fs::read_dir(base).unwrap().flatten().map(|e| e.file_name().to_string_lossy().to_string()).collect();
    v.sort();
    v
}

fn load(world: &str) -> Result<Arc<Mission>, String> {
    let dir = script::mission_dir(world).ok_or("no scripts")?;
    Mission::load(world, &dir).map(Arc::new)
}

/// The rows of every mission's groups, read once.
fn names() -> Arc<RowNames> {
    static N: OnceLock<Arc<RowNames>> = OnceLock::new();
    N.get_or_init(|| {
        let groups = worlds().iter().filter_map(|w| load(w).ok()).flat_map(|m| m.encounter_groups().chain([m.group]).collect::<Vec<_>>()).collect();
        Arc::new(RowNames::load(&script::rows_file(), &groups).unwrap())
    })
    .clone()
}

/// The missions that do not reach their end here, and why (docs/mission-scripts.md, "Audit"). Anything else that
/// stops is something the interpreter no longer does.
const UNFINISHED: [&str; 5] = ["mars_portal_2", "mars_portal_2_com01", "raid_epiphany", "raid_promise", "strike_reliquary"];

#[test]
fn every_mission_runs_to_its_end_but_the_known_ones() {
    let mut unfinished = Vec::new();
    for w in worlds() {
        let o = run(load(&w).unwrap(), names(), false);
        let stopped: Vec<_> = o.notes.iter().filter(|n| n.starts_with("stopped: ") || n.starts_with("no row: ")).collect();
        assert!(stopped.is_empty(), "{w}: {stopped:?}");
        if o.completed {
            assert_eq!(o.phases_begun, o.phases, "{w}");
        } else {
            assert!(!o.blocked.is_empty(), "{w} waits for something nobody knows of, after {} of {} phases", o.phases_begun, o.phases);
            unfinished.push(w);
        }
    }
    assert_eq!(unfinished, UNFINISHED);
}

/// Where a script names a squad's objective itself, the squad's name (`squads::task_by_name`) must not say another.
#[test]
fn squad_names_agree_with_the_scripts_objectives() {
    let names = names();
    let (mut told, mut said) = (0, 0);
    for w in ["moon_raid_1", "raid_epiphany", "raid_promise", "venus_raid_1"] {
        let commands = run(load(w).unwrap(), names.clone(), true).commands;
        // the raids' scripts give no tasks: a squad with one has its orders from its name
        let by_name: HashSet<RowKey> = commands.iter().filter_map(|c| if let Command::SquadTask(k, _) = c { Some(*k) } else { None }).collect();
        let mut orders: BTreeMap<RowKey, BTreeSet<RowKey>> = BTreeMap::new();
        for c in &commands {
            if let Command::SquadObjective(k, o) = c {
                if !by_name.contains(k) {
                    orders.entry(*k).or_default().insert(*o);
                }
            }
        }
        for (k, given) in orders {
            told += 1;
            if let Some((o, task)) = squads::task_by_name(k, names.name(k).unwrap(), |o| names.name(o).map(String::from)) {
                assert!(given.contains(&o), "{w}: {}: {task}: {o:?} not {given:?}", names.name(k).unwrap());
                said += 1;
            }
        }
    }
    println!("{told} squads told, {said} by name");
    assert!(told > 500 && said >= 40, "{told} squads told their objective, {said} by name too");
}

/// One mission's commands, for looking into it: D1B_AUDIT_WORLD=<world>, and the scripts' log on stdout.
#[test]
#[ignore = "prints one mission's run"]
fn trace_of_one_mission() {
    let _ = tracing_subscriber::fmt().with_ansi(false).without_time().try_init();
    let w = std::env::var("D1B_AUDIT_WORLD").expect("D1B_AUDIT_WORLD");
    let o = run(load(&w).unwrap(), names(), false);
    println!("{} of {} phases, completed {}, {} s; blocked on {:?}", o.phases_begun, o.phases, o.completed, o.seconds, o.blocked);
}

#[test]
#[ignore = "prints the audit tables"]
fn audit_of_every_mission() {
    let mut blocks: BTreeMap<String, BTreeSet<String>> = BTreeMap::new();
    let mut needs: BTreeMap<String, BTreeSet<String>> = BTreeMap::new();
    let mut silent: BTreeMap<String, BTreeSet<String>> = BTreeMap::new();
    let mut detail = Vec::new();
    println!("| world | phases | completes | blocked on | needs later |\n|---|---|---|---|---|");
    for w in worlds() {
        let m = match load(&w) {
            Ok(m) => m,
            Err(e) => {
                println!("| {w} | - | no: {e} | | |");
                continue;
            }
        };
        let a = run(m.clone(), names(), false);
        let b = run(m, names(), true);
        let list = |s: &BTreeSet<String>| s.iter().cloned().collect::<Vec<_>>().join(", ");
        let later: BTreeSet<String> = b.assumed.union(&b.blocked).filter(|x| !a.blocked.contains(*x)).cloned().collect();
        println!("| {w} | {}/{} | {} | {} | {}{} |", a.phases_begun, a.phases, if a.completed { format!("yes, {} s", a.seconds) } else { "no".into() }, if a.completed { String::new() } else { list(&a.blocked) }, list(&later), if b.completed { "" } else { " (still does not end)" });
        for k in &b.asked {
            detail.push(format!("asked\t{w}\t{:08x}\t{}\t{}", k.group, k.kind, k.index));
        }
        let placed: BTreeSet<RowKey> = b.commands.iter().filter_map(|c| if let Command::Place(k) = c { Some(*k) } else { None }).collect();
        for k in placed {
            detail.push(format!("placed\t{w}\t{:08x}\t{}\t{}", k.group, k.kind, k.index));
        }
        for c in &b.commands {
            if let Command::SquadObjective(k, o) = c {
                detail.push(format!("objective\t{w}\t{:08x}\t{}\t{}", k.group, k.index, o.index));
            }
        }
        if !a.completed {
            for x in &a.blocked {
                blocks.entry(x.clone()).or_default().insert(w.clone());
            }
        }
        for x in b.assumed.union(&b.blocked) {
            needs.entry(x.clone()).or_default().insert(w.clone());
        }
        for x in a.notes.union(&b.notes) {
            silent.entry(x.clone()).or_default().insert(w.clone());
        }
    }
    if let Ok(path) = std::env::var("D1B_AUDIT_ROWS") {
        std::fs::write(path, detail.join("\n")).unwrap();
    }
    for (title, t) in [("holds the mission", blocks), ("would hold it somewhere", needs), ("noted", silent)] {
        println!("\n{title}");
        let mut v: Vec<_> = t.into_iter().collect();
        v.sort_by_key(|(k, w)| (std::cmp::Reverse(w.len()), k.clone()));
        for (k, w) in v {
            println!("{}\t{k}\t{}", w.len(), if w.len() < 4 { w.into_iter().collect::<Vec<_>>().join(" ") } else { String::new() });
        }
    }
}
