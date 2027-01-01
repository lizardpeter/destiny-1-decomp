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

use crate::members::Order;
use crate::script::{self, Command, MemberOp, Mission, ObjectOp, RowNames, Shared, Stage, World};
use crate::sensor::{kind, RowKey};
use crate::squads::{self, Squad};

/// Simulated ticks (100 ms) until the player is ready, a trigger asked about is entered, a squad is seen alive,
/// a squad is dead, a cinematic is over, and an unknown wait is taken as met in the second run.
const READY: u64 = 10;
const REACH: u64 = 20;
const TO_A_BEACON: u64 = 250;
const LEAVE: u64 = 120;
const APPEAR: u64 = 10;
const DIE: u64 = 50;
const FILM: u64 = 50;
/// until a member has carried out its orders, a dropship flying away among them
const CARRY_OUT: u64 = 50;
/// The party fights before it walks on: with nothing new for so long, it goes to the areas that scripts ask about.
const WALK_ON: u64 = 2000;
const PATIENCE: u64 = 100;
/// A mission in which nothing has happened for this long goes no further (the longest wait written in the
/// scripts is far shorter).
const STUCK: u64 = 6500;

#[derive(Default)]
struct LabState {
    tick: u64,
    threads: usize,
    waiting: usize,
    /// threads asleep, by the tick they wake at
    asleep: BTreeMap<u64, (usize, Arc<Condvar>)>,
    over: bool,
    /// rows the scripts asked about since the last tick
    asked: BTreeSet<RowKey>,
    /// groups whose area they asked about
    areas: BTreeSet<u32>,
    /// what is unknown and waited on: the first and last tick, and why
    holds: BTreeMap<String, (u64, u64, BTreeSet<String>)>,
    notes: BTreeSet<String>,
    assumed: BTreeSet<String>,
}

impl LabState {
    /// The next tick: who waits for it and who sleeps until it goes on.
    fn advance(&mut self) {
        self.tick += 1;
        self.waiting = 0;
        while let Some(bed) = self.asleep.first_entry().filter(|b| *b.key() <= self.tick) {
            bed.remove().1.notify_all();
        }
    }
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
        if s.over {
            return;
        }
        let t = s.tick;
        s.waiting += 1;
        self.idle.notify_one();
        drop(self.turn.wait_while(s, |s| s.tick == t).unwrap());
    }
    fn sleep(&self, until: Duration, _: &dyn Fn() -> bool) {
        let mut s = self.s.lock().unwrap();
        let at = until.as_micros().div_ceil(script::TICK.as_micros()) as u64;
        if at <= s.tick || s.over {
            return;
        }
        let bed = s.asleep.entry(at).or_default();
        bed.0 += 1;
        let bell = bed.1.clone();
        self.idle.notify_one();
        drop(bell.wait_while(s, |s| s.tick < at && !s.over).unwrap());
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
    fn asked_for_area(&self, group: u32) {
        self.s.lock().unwrap().areas.insert(group);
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
    /// the objectives the scripts gave squads
    given: HashMap<RowKey, Vec<RowKey>>,
    /// every trigger, volume and object the scripts asked about
    asked: BTreeSet<RowKey>,
}

/// What the simulated party does.
#[derive(Clone, Copy, PartialEq)]
enum Party {
    /// it goes through each volume and on
    Passes,
    /// it stays in every volume the scripts ask about, and nobody it fights gets to where he is sent (plates to hold)
    Holds,
    /// as `Passes`, but it dies once in each darkness zone (`@hard_wipe`), this many ticks after the phase begins
    Dies(u64),
}

fn run(mission: Arc<Mission>, names: Arc<RowNames>, assume: bool) -> Outcome {
    run_as(mission, names, assume, Party::Passes)
}

fn run_as(mission: Arc<Mission>, names: Arc<RowNames>, assume: bool, party: Party) -> Outcome {
    let lab = Arc::new(Lab { assume, s: Default::default(), turn: Condvar::new(), idle: Condvar::new() });
    let world: Shared = Default::default();
    let phases = mission.phase_names().len();
    let patrol = mission.world.starts_with("patrol_");
    script::start_on(mission, names, world.clone(), None, lab.clone());
    let mut due: BTreeMap<u64, Vec<Event>> = BTreeMap::from([(READY, vec![Event::Ready])]);
    let mut placed: HashMap<RowKey, Squad> = HashMap::new();
    let mut commands = Vec::new();
    let mut asked: BTreeSet<RowKey> = BTreeSet::new();
    let mut coming: HashSet<RowKey> = HashSet::new();
    let mut objects: HashMap<RowKey, (bool, bool)> = HashMap::new();
    let mut carryable: HashSet<RowKey> = HashSet::new();
    let mut news = 0;
    let mut standing: HashSet<RowKey> = HashSet::new();
    let mut members: HashMap<RowKey, Body> = HashMap::new();
    let mut bodies: HashMap<RowKey, i64> = HashMap::new();
    let mut seen: HashSet<String> = HashSet::new();
    let mut dies: Option<u64> = None;
    let tick = loop {
        // every script thread waits for the next tick
        let mut s = lab.s.lock().unwrap();
        let (g, late) = lab.idle.wait_timeout_while(s, Duration::from_secs(20), |s| s.waiting + s.asleep.values().map(|b| b.0).sum::<usize>() < s.threads).unwrap();
        assert!(!late.timed_out(), "a script runs without ever waiting");
        s = g;
        let t = s.tick;
        for k in std::mem::take(&mut s.asked) {
            asked.insert(k);
            // an object nobody can use is something to destroy
            if k.kind == kind::OBJECT && objects.get(&k) == Some(&(true, false)) && standing.insert(k) {
                due.entry(t + APPEAR).or_default().push(Event::Stands(k, true));
                due.entry(t + DIE).or_default().push(Event::Stands(k, false));
            }
            let there = !world.lock().unwrap().triggered.contains(&k) && k.kind != kind::OBJECT || objects.get(&k) == Some(&(true, true));
            if there && coming.insert(k) {
                // (the hidden mission of a patrol starts when no other was taken for 18 s)
                let reach = if patrol && k.kind == kind::OBJECT { TO_A_BEACON } else { REACH };
                due.entry(t + reach).or_default().push(if k.kind == kind::PLAYER_MONITOR { Event::Inside(k, true) } else { Event::Reach(k) });
            }
        }
        let to = if t > news + WALK_ON { std::mem::take(&mut s.areas) } else { BTreeSet::new() };
        let mut w = world.lock().unwrap();
        if to.iter().any(|g| !w.areas.contains(g)) {
            let now: HashSet<u32> = w.areas.iter().copied().chain(to).collect();
            w.areas_change(now.clone(), now);
            news = t;
        }
        // a patrol goes on in an area with enemies: a kill every 2 s, now and then something they dropped, an orb, a wave
        if patrol && t % 20 == 0 {
            w.killed();
            if t % 60 == 0 {
                w.picked_up(|_| true);
                for name in ["player_created_orb", "emote"] {
                    *w.incidents.entry(script::fnv1(name)).or_default() += 1;
                }
            }
        }
        let new = std::mem::take(&mut w.commands);
        // (scenery that moves for ever, or a wave that comes back again and again, is no progress)
        for c in &new {
            if seen.insert(format!("{c:?}")) {
                news = t;
            }
        }
        for c in &new {
            match c {
                Command::Cinematic(k) => due.entry(t + FILM).or_default().push(Event::Filmed(*k)),
                Command::Object(_, ObjectOp::Icon(..) | ObjectOp::Marker(_)) => {}
                Command::Object(k, op) => {
                    // (as the host: one never made is there once somebody may use it)
                    let (there, enabled) = objects.entry(*k).or_insert((*op == ObjectOp::Enable, false));
                    match op {
                        ObjectOp::Create => {
                            *there = true;
                            standing.remove(k);
                        }
                        ObjectOp::Destroy => *there = false,
                        ObjectOp::Enable => *enabled = true,
                        ObjectOp::Disable => {
                            *enabled = false;
                            coming.remove(k);
                        }
                        ObjectOp::Carryable => {
                            *enabled = true;
                            carryable.insert(*k);
                        }
                        ObjectOp::DevicePosition(_) | ObjectOp::SnapDevice(_) | ObjectOp::DevicePower(_) | ObjectOp::Icon(..) | ObjectOp::Marker(_) => {}
                    }
                }
                Command::Phase { hard_wipe, .. } => {
                    dies = if let (true, Party::Dies(after)) = (*hard_wipe, party) { Some(t + after) } else { None };
                }
                Command::Reset(k) => {
                    objects.remove(k);
                    carryable.remove(k);
                    standing.remove(k);
                    coming.remove(k);
                    bodies.remove(k);
                    if let Some(q) = placed.get_mut(k) {
                        *q = Squad { generation: q.generation + 1, none: Some(squads::NoBodies::Removed), ..Default::default() };
                    }
                    for m in squads::members(*k).into_iter().map(|(m, _)| m).chain([*k]) {
                        if let Some(m) = members.get_mut(&m) {
                            m.next(false);
                        }
                    }
                }
                Command::SquadCounts(k, n) => placed.entry(*k).or_default().counts = Some(n.clone()),
                Command::Place(k) | Command::Respawn(k) => {
                    let q = placed.entry(*k).or_default();
                    let before = q.generation;
                    // as the host does (ah.rs, script_tick)
                    if matches!(c, Command::Place(_)) {
                        q.generation = q.generation.max(1);
                    } else {
                        q.generation += 1;
                    }
                    let away = q.none.take().is_some();
                    q.own = squads::members(*k).iter().filter(|(m, _)| w.own.contains(m)).fold(0, |o, (_, cell)| o | 1 << cell);
                    if let Some(cells) = squads::cells(*k).filter(|_| q.generation != before || away) {
                        let n = q.wanted(cells).iter().map(|n| *n as i64).sum();
                        // (one that is only named members is reported by them)
                        if n > 0 || q.own == 0 {
                            due.entry(t + APPEAR).or_default().push(Event::Alive(*k, q.generation, n));
                            due.entry(t + DIE).or_default().push(Event::Alive(*k, q.generation, 0));
                        }
                    }
                }
                Command::SquadAway(k, _) => {
                    let q = placed.entry(*k).or_default();
                    q.generation += 1;
                    q.none = Some(squads::NoBodies::Removed);
                    bodies.remove(k);
                    for (m, _) in squads::members(*k) {
                        members.entry(m).or_default().next(false);
                    }
                }
                Command::Member(k, op) => {
                    let m = members.entry(*k).or_default();
                    match op {
                        MemberOp::Place => {
                            m.next(true);
                            due.entry(t + APPEAR).or_default().push(Event::Member(*k, m.placement, true));
                            due.entry(t + DIE).or_default().push(Event::Shot(*k, m.placement));
                        }
                        MemberOp::Away(_) => m.next(false),
                        MemberOp::Execute(orders) => {
                            let dropship = |o: &Order| matches!(o, Order::Ability(name, ..) if *name == script::fnv1("dropship"));
                            m.carries |= orders.iter().any(dropship);
                            m.orders += 1;
                            due.entry(t + CARRY_OUT).or_default().push(Event::Done(*k, m.placement, m.orders));
                            // its way in has the ability first and points to fly to behind it; what ends in the
                            // ability is its way out
                            if orders.last().is_some_and(dropship) {
                                due.entry(t + CARRY_OUT).or_default().push(Event::Member(*k, m.placement, false));
                            }
                        }
                        MemberOp::Drop(_) => {
                            m.carries = true;
                            m.drops += 1;
                            due.entry(t + APPEAR).or_default().push(Event::Dropped(*k, m.placement, m.drops));
                        }
                    }
                }
                _ => {}
            }
        }
        commands.extend(new);
        for e in due.remove(&t).unwrap_or_default() {
            if seen.insert(e.what()) {
                news = t;
            }
            match e {
                Event::Ready => w.ready = true,
                Event::Reach(k) => {
                    if k.kind == kind::OBJECT {
                        w.used.insert(k);
                        if carryable.contains(&k) {
                            w.held.insert(k);
                        }
                    } else {
                        // a trigger armed again is entered again
                        w.triggered.insert(k);
                        coming.remove(&k);
                    }
                }
                Event::Inside(k, inside) => {
                    w.monitors.insert(k, (inside, inside as i64));
                    if inside {
                        w.entered.insert(k);
                    }
                    if inside && party != Party::Holds {
                        due.entry(t + LEAVE).or_default().push(Event::Inside(k, false));
                    } else if !inside {
                        coming.remove(&k);
                    }
                }
                Event::Alive(k, generation, n) => {
                    if placed.get(&k).is_some_and(|q| q.generation == generation) {
                        for _ in n..bodies.get(&k).copied().unwrap_or(0) {
                            w.killed();
                        }
                        bodies.insert(k, n);
                        report(&mut w, k, &bodies, &members, t, party);
                        let own = w.own.clone();
                        w.members_alive.extend(squads::members(k).into_iter().filter(|(m, _)| !own.contains(m)).map(|(m, _)| (m, n > 0)));
                    }
                }
                Event::Member(k, placement, alive) => {
                    if members.get(&k).is_some_and(|m| m.up && m.placement == placement) {
                        members.get_mut(&k).unwrap().alive = alive;
                        w.members_alive.insert(k, alive);
                        w.member_health.insert(k, alive as i64 as f64);
                        if !alive {
                            w.dropping.remove(&k);
                        }
                        if let Some((squad, _)) = squads::member(k) {
                            report(&mut w, squad, &bodies, &members, t, party);
                        }
                    }
                }
                Event::Shot(k, placement) => {
                    if members.get(&k).is_some_and(|m| m.placement == placement && !m.carries) {
                        due.entry(t + 1).or_default().push(Event::Member(k, placement, false));
                    }
                }
                Event::Dropped(k, placement, drops) => {
                    if members.get(&k).is_some_and(|m| m.placement == placement && m.drops == drops) {
                        w.dropping.remove(&k);
                    }
                }
                Event::Done(k, placement, orders) => {
                    if members.get(&k).is_some_and(|m| m.placement == placement && m.orders == orders) {
                        w.member_busy.insert(k, false);
                    }
                }
                Event::Stands(k, stands) => {
                    w.objects_alive.insert(k, stands);
                }
                Event::Filmed(k) => {
                    w.cinematics_done.insert(k);
                }
            }
        }
        if dies == Some(t) {
            // everything it does and all it meets is news again
            (dies, news) = (None, t);
            seen.clear();
            w.wipes += 1;
        }
        if w.finished || t > news + STUCK {
            w.stop = true;
            break t;
        }
        drop(w);
        s.advance();
        lab.turn.notify_all();
    };
    let mut s = lab.s.lock().unwrap();
    let mut blocked: BTreeSet<String> = s.holds.values().filter(|h| h.1 + 2 >= tick).flat_map(|h| h.2.iter().cloned()).collect();
    // an object asked about that nobody can use
    if !commands.iter().any(|c| matches!(c, Command::EndGame(_))) {
        let shut = asked.iter().filter(|k| k.kind == kind::OBJECT && objects.get(k) != Some(&(true, true)) && !standing.contains(k) && !world.lock().unwrap().used.contains(k));
        blocked.extend(shut.map(|_| "an interactable the script never creates or enables".to_string()));
    }
    let (notes, assumed) = (s.notes.clone(), s.assumed.clone());
    // the woken scripts see the stop and end
    s.over = true;
    s.advance();
    for (_, bell) in std::mem::take(&mut s.asleep).into_values() {
        bell.notify_all();
    }
    lab.turn.notify_all();
    drop(s);
    let phases_begun = commands.iter().filter(|c| matches!(c, Command::Phase { .. })).count();
    let completed = commands.iter().any(|c| matches!(c, Command::EndGame(_))) && !notes.iter().any(|n| n.starts_with("stopped: "));
    let given = std::mem::take(&mut world.lock().unwrap().given);
    Outcome { phases, phases_begun, completed, blocked, notes, assumed, seconds: tick / 10, commands, asked, given }
}

#[derive(Debug)]
enum Event {
    Ready,
    /// a trigger entered, an object used
    Reach(RowKey),
    Inside(RowKey, bool),
    Stands(RowKey, bool),
    /// a squad's own bodies, of this generation of it
    Alive(RowKey, i64, i64),
    /// a named member with a row of its own, of this placement: there or gone; hit by the player, who kills no
    /// carrier; done with this drop, these orders
    Member(RowKey, u32, bool),
    Shot(RowKey, u32),
    Dropped(RowKey, u32, u32),
    Done(RowKey, u32, u32),
    Filmed(RowKey),
}

impl Event {
    /// The event whatever the time it comes: the same one of a later wave says nothing new.
    fn what(&self) -> String {
        match self {
            Event::Alive(k, _, n) => format!("{k:?} {n}"),
            Event::Member(k, _, there) => format!("{k:?} {there}"),
            Event::Shot(k, _) => format!("{k:?} shot"),
            Event::Dropped(k, ..) => format!("{k:?} dropped"),
            Event::Done(k, ..) => format!("{k:?} done"),
            e => format!("{e:?}"),
        }
    }
}

/// A named member's body in the simulated client.
#[derive(Default)]
struct Body {
    placement: u32,
    up: bool,
    alive: bool,
    /// a dropship or a storm: it flies, or it has brought a squad
    carries: bool,
    drops: u32,
    orders: u32,
}

impl Body {
    fn next(&mut self, up: bool) {
        *self = Body { placement: self.placement + 1, up, ..Body::default() };
    }
}

/// What the host makes of the client's senses of a squad and of its members with rows of their own.
fn report(w: &mut World, squad: RowKey, bodies: &HashMap<RowKey, i64>, members: &HashMap<RowKey, Body>, t: u64, party: Party) {
    let own = squads::members(squad).iter().filter(|(m, _)| w.own.contains(m) && members.get(m).is_some_and(|b| b.alive)).count() as i64;
    let n = bodies.get(&squad).copied().unwrap_or(0) + own;
    w.report_squad(squad, Some(n), script::TICK * t as u32);
    w.squad_in_area.insert(squad, if party == Party::Holds { 0 } else { n });
}

fn worlds() -> Vec<String> {
    let base = PathBuf::from(concat!(env!("CARGO_MANIFEST_DIR"), "/../third_party/p3n1cillin__d1reimagined-source/ps4/scripts/56578"));
    let mut v: Vec<String> = std::fs::read_dir(base).unwrap().flatten().map(|e| e.file_name().to_string_lossy().to_string()).filter(|w| script::mission_dir(w).is_some() && !w.starts_with("ambient_") && !w.starts_with("patrol_")).collect();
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
const UNFINISHED: [&str; 1] = ["venus_raid_1"];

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
            unfinished.push(w);
        }
    }
    assert_eq!(unfinished, UNFINISHED);
}

/// The four planets' patrols: every kind of mission their beacons give is given, carried out and paid, and the hidden one comes by
/// itself. (A patrol has no end: it runs until nothing new happens.)
#[test]
fn a_patrols_beacons_give_every_kind_of_mission() {
    // the incidents of a mission done: kill, survey, target, collect, scan, race, Taken, hidden
    const DONE: [u32; 8] = [0xb91e_0757, 0x382e_9e8f, 0x994c_eb7e, 0x03e9_5200, 0xff99_22d9, 0x955a_8821, 0xde1e_0531, 0x38e1_fd1c];
    for w in ["patrol_deltas_com01", "patrol_accel_com01", "patrol_shat_com01", "patrol_plains_com01"] {
        let mission = load(w).unwrap();
        let groups = mission.encounter_groups().chain([mission.group]).collect();
        let o = run(mission, Arc::new(RowNames::load(&script::rows_file(), &groups).unwrap()), false);
        let wrong: Vec<_> = o.notes.iter().filter(|n| *n != "insertion_point").collect();
        assert!(wrong.is_empty(), "{w}: {wrong:#?}");
        let mut paid: BTreeMap<u32, usize> = BTreeMap::new();
        for c in &o.commands {
            if let Command::PatrolMission { incident, .. } = c {
                *paid.entry(incident.unwrap()).or_default() += 1;
            }
        }
        println!("{w}: {} s, {paid:x?}", o.seconds);
        for d in DONE {
            assert!(paid.contains_key(&d), "{w}: none of {d:08x} was done: {paid:x?}");
        }
    }
}

/// A party that is wiped out in each darkness zone, soon or late in the fight, still gets to the end: the phase begins
/// again with everything it needs, and what it had made before is taken back.
#[test]
fn every_mission_goes_on_after_wipes() {
    let (mut wiped, mut unfinished) = (0, Vec::new());
    for w in worlds() {
        let mission = load(&w).unwrap();
        for after in [40, 300, 1200] {
            let o = run_as(mission.clone(), names(), false, Party::Dies(after));
            let again = o.commands.iter().filter(|c| matches!(c, Command::Restarted)).count();
            if again == 0 {
                // no darkness zone, or none that lasts so long
                break;
            }
            wiped += again;
            let stopped: Vec<_> = o.notes.iter().filter(|n| n.starts_with("stopped: ")).collect();
            assert!(stopped.is_empty(), "{w}, wiped after {after}: {stopped:?}");
            if !o.completed {
                unfinished.push(format!("{w} after {after}: {:?}", o.blocked));
            }
        }
    }
    assert!(wiped >= 39, "{wiped} wipes");
    let known: Vec<_> = unfinished.iter().filter(|u| !UNFINISHED.iter().any(|k| u.starts_with(k))).collect();
    assert!(known.is_empty(), "{known:#?}");
}

/// Where a script names a squad's objective itself, the squad's name (`squads::task_by_name`) must not say another.
#[test]
fn squad_names_agree_with_the_scripts_objectives() {
    let names = names();
    let (mut told, mut said) = (0, 0);
    let mut others = Vec::new();
    for w in worlds() {
        for (k, given) in run(load(&w).unwrap(), names.clone(), true).given {
            told += 1;
            if let Some((o, task)) = squads::task_by_name(k, names.name(k).unwrap(), |o| names.name(o).map(String::from)) {
                said += 1;
                if !given.contains(&o) {
                    others.push(format!("{w}: {}: {task}: {:?} not {:?}", names.name(k).unwrap(), names.name(o), given.iter().map(|g| names.name(*g)).collect::<Vec<_>>()));
                }
            }
        }
    }
    // what a script says goes; nearly all these objectives were chosen by D1 Reimagined's generator, so this shows
    // that two readings of the packages agree, not that either is what the original scripts said
    assert_eq!(others.len(), 1, "{others:#?}");
    assert!(others[0].contains("sq_pike_b"), "{others:#?}");
    println!("{told} squads told, {said} by name");
    assert!(told > 2000 && said > 200, "{told} squads told their objective, {said} by name too");
}

/// The task a script gives a squad is one of the objective's it gave it before: by name, by the hash of one (`"0x81B1F773"`)
/// or by number. 11 are not, all plain names. (87 were not when a hash was only read as the task's own name:
/// `squads::task_meant`.)
#[test]
fn tasks_are_the_objectives_own() {
    let names = names();
    let (mut told, mut unknown) = (0, BTreeSet::new());
    for w in worlds() {
        let mut objective: HashMap<RowKey, RowKey> = HashMap::new();
        for c in run(load(&w).unwrap(), names.clone(), true).commands {
            if let Command::SquadObjective(k, o) = &c {
                objective.insert(*k, *o);
                continue;
            }
            // (as the host: a squad nobody gave one has its group's only objective)
            let of = |k: &RowKey| objective.get(k).copied().or_else(|| squads::only_objective(k.group));
            let (k, task, name) = match &c {
                Command::SquadTask(k, t) => (k, of(k).and_then(|o| squads::task(o, t)), t.clone()),
                Command::SquadTaskAt(k, i) => (k, of(k).and_then(|o| squads::task_at(o, *i)), i.to_string()),
                _ => continue,
            };
            told += 1;
            if task.is_none() {
                unknown.insert(format!("{w}: {} {name} of {:?}", names.name(*k).unwrap_or("?"), of(k).and_then(|o| names.name(o))));
            }
        }
    }
    assert!(told > 1400 && unknown.len() <= 11, "{told} tasks, {} unknown: {unknown:#?}", unknown.len());
}

/// A squad that is placed with an objective has one of its tasks: without one, members may never leave the closet they
/// are made in (`squads::task_by_place`). Those that still have none come into being inside a station, or their
/// definition has no spawn point to judge by.
#[test]
fn placed_squads_have_a_station() {
    let names = names();
    let (mut placed, mut ruled, mut without) = (0, 0, BTreeSet::new());
    for w in worlds() {
        let mut orders: HashMap<RowKey, (Option<RowKey>, bool)> = HashMap::new();
        for c in run(load(&w).unwrap(), names.clone(), true).commands {
            match c {
                Command::SquadObjective(k, o) => *orders.entry(k).or_default() = (Some(o), false),
                Command::SquadTask(k, _) | Command::SquadTaskAt(k, _) => orders.entry(k).or_insert((squads::only_objective(k.group), false)).1 = true,
                Command::Place(k) => {
                    placed += 1;
                    let (o, task) = *orders.entry(k).or_insert((squads::only_objective(k.group), false));
                    if let Some(o) = o.filter(|o| !task && squads::task_at(*o, 0).is_some()) {
                        if without.insert(format!("{w}: {} of {:?}", names.name(k).unwrap_or("?"), names.name(o))) && !squads::has_spawn_point(k) {
                            ruled += 1;
                        }
                    }
                }
                _ => {}
            }
        }
    }
    println!("{placed} placements, {} squads without a task, {ruled} of them placed by a rule: {without:#?}", without.len());
    assert!(placed > 5000 && without.len() <= WITHOUT_TASK, "{placed} placements, {} squads without a task", without.len());
}
/// 1170 when measured; the scripts of a mission run side by side, so a few placements differ from run to run
const WITHOUT_TASK: usize = 1180;

/// One mission's commands, for looking into it: D1B_AUDIT_WORLD=<world>, D1B_AUDIT_HOLDS=1 for the party that holds, and the scripts' log on stdout.
#[test]
#[ignore = "prints one mission's run"]
fn trace_of_one_mission() {
    let _ = tracing_subscriber::fmt().with_ansi(false).without_time().try_init();
    let w = std::env::var("D1B_AUDIT_WORLD").expect("D1B_AUDIT_WORLD");
    let party = if std::env::var_os("D1B_AUDIT_HOLDS").is_some() { Party::Holds } else { Party::Passes };
    let o = run_as(load(&w).unwrap(), names(), false, party);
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
    let only = std::env::var("D1B_AUDIT_WORLD").ok();
    for w in worlds().into_iter().filter(|w| only.as_ref().is_none_or(|o| w.contains(o.as_str()))) {
        let m = match load(&w) {
            Ok(m) => m,
            Err(e) => {
                println!("| {w} | - | no: {e} | | |");
                continue;
            }
        };
        let from = std::time::Instant::now();
        let a = run(m.clone(), names(), false);
        let b = run(m, names(), true);
        eprintln!("{w}: {:.1} s", from.elapsed().as_secs_f32());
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
