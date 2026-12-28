//! Quests and bounties: what a vendor offers, taken or declined; the goals of what a character carries; what comes when
//! they are met.
//!
//! A quest line has an unlock counter that holds the value of the step the character is at (0: never offered) and a flag
//! for one that was declined or abandoned; the item of the step is carried in the Quests section. An item with goals keeps
//! how far each is itself. When they are met, a step goes by itself and a bounty when the player hands it in: the item goes, its
//! rewards come, and a line's next step does (0026ea60, 0026ebf0, 0026ef30: the client has the server's code for it). The
//! lines, steps, goals, rewards and conversations are the client's own data (tools/packages/quests.py).
//!
//! What an answer or a step pays is a reward bundle retail clients do not have; what is used here is the rewards the item shows.
//! - The item says how much for bounties and a few lines. Where it says 0, the amounts are **placeholders** (`UNSTATED`).
//! - Consecutive steps often show the same reward ("reach level 4", "talk to Cayde"): it is paid with the last of them.
//! - "Armor Upgrade", "Legendary Weapon" and the like are gear for that slot, picked like an engram's (**placeholder**).
//! What a goal counts is not in the client either; quest_items.tsv has it for the goals the backend can see. A kill says what did it and
//! to whom (ah::KillReport). Not here: the Crucible's, patrols, public events, a fireteam's kills together, waiting for a day.

use crate::account::Character;
use crate::ah::KillReport;
use crate::trade::Work;
use std::{collections::{HashMap, HashSet}, sync::OnceLock};

/// {i8 vendor, i16 conversation, i16 answer, i32 sale (-1: none)}
pub const ANSWER: u16 = 0x388;

pub struct Line {
    pub counter: i32,
    abandoned: i32,
    /// (counter value, item index)
    pub steps: Vec<(i32, usize)>,
    rewards: Vec<(usize, i32)>,
}

/// What counts for a goal.
#[derive(Clone, Debug, PartialEq)]
enum Goal {
    Unknown,
    Level(i32),
    /// one of these completed
    Activity(HashSet<i32>),
    /// a rare or legendary weapon of this type dismantled
    Salvage(&'static str),
    Equip { weapon: bool },
    Bounty,
    Kill(Kills),
}

/// Which kills count: all of `which` is true of the kill.
#[derive(Clone, Debug, PartialEq, Default)]
struct Kills {
    which: Vec<Which>,
    /// a death starts it over
    deathless: bool,
    /// it counts one each time that many come within so many seconds
    streak: Option<(usize, i64)>,
}

#[derive(Clone, Debug, PartialEq)]
enum Which {
    /// a tag of the damage among these
    How(Vec<u32>),
    Weapon,
    Element(i64),
    /// a tag of the victim among these; a Taken one is no Fallen, Hive, Vex or Cabal any more (as in the client's rules: 1220)
    Victim(Vec<u32>, bool),
    In(HashSet<i32>),
}

impl Which {
    fn is(&self, kill: &KillReport, activity: i32) -> bool {
        let of = |have: &[u32], want: &[u32]| have.iter().any(|t| want.contains(t));
        match self {
            Which::How(tags) => of(&kill.how, tags),
            Which::Weapon => !of(&kill.how, tags_of("ability")),
            Which::Element(e) => kill.element == *e,
            Which::Victim(tags, race) => of(&kill.victim_tags, tags) && !(*race && of(&kill.victim_tags, tags_of("taken"))),
            Which::In(rows) => rows.contains(&activity),
        }
    }
}

/// The tags that name a kind of kill (tools/packages/kill_rules.py).
fn tags_of(kind: &str) -> &'static [u32] {
    static T: OnceLock<HashMap<&str, Vec<u32>>> = OnceLock::new();
    T.get_or_init(|| {
        table(include_str!("../../analysis/ps4-0133/investment/kill_tags.tsv"))
            .map(|c| (c[0], c[1].split(',').map(|t| u32::from_str_radix(t, 16).expect("a tag")).collect()))
            .collect()
    }).get(kind).unwrap_or_else(|| panic!("no kind of kill {kind:?}"))
}

fn kills(text: &'static str) -> Kills {
    let mut k = Kills::default();
    for c in text.split('+') {
        match c.split_once('=') {
            Some(("how", kinds)) => k.which.push(Which::How(kinds.split('|').flat_map(|n| tags_of(n)).copied().collect())),
            // the damage types as a kill report has them: a Fallen's shock pistol 2, a Gunslinger's grenade 3 (seen); Void by the rules
            Some(("element", e)) => k.which.push(Which::Element(match e { "void" => 1, "arc" => 2, "solar" => 3, _ => panic!("{e:?}") })),
            Some(("victim", v)) => k.which.push(Which::Victim(tags_of(v).to_vec(), !matches!(v, "major" | "taken"))),
            Some(("in", rows)) => k.which.push(Which::In(rows.split('/').map(|r| r.parse().expect("an activity")).collect())),
            Some(("streak", s)) => {
                let (n, seconds) = s.split_once('/').expect("n/seconds");
                k.streak = Some((n.parse().expect("a number"), seconds.parse().expect("seconds")));
            }
            None if c == "weapon" => k.which.push(Which::Weapon),
            None if c == "deathless" => k.deathless = true,
            _ => panic!("a kill that is {c:?}"),
        }
    }
    k
}

/// Something that happened, as goals count it.
pub enum Event {
    Completed(i32),
    Dismantled(usize),
    Equipped(usize),
    Bounty,
    /// in the activity
    Killed(KillReport, i32),
    Died,
}

/// An item with goals: a quest's step, or a bounty.
struct Held {
    all: bool,
    by_itself: bool,
    targets: Vec<i32>,
    goals: Vec<Goal>,
    rewards: Vec<(usize, i32)>,
}

fn table(text: &'static str) -> impl Iterator<Item = Vec<&'static str>> {
    text.lines().filter(|l| !l.starts_with('#')).skip(1).map(|l| l.split('\t').collect())
}

/// `a:b,a:b`
fn pairs(text: &str) -> Vec<(usize, i32)> {
    text.split(',').filter(|s| !s.is_empty()).map(|s| {
        let (a, b) = s.split_once(':').expect("item:amount");
        (a.parse().expect("an item"), b.parse().expect("an amount"))
    }).collect()
}

fn goal(text: &'static str) -> Goal {
    match text.split_once(':') {
        Some(("level", n)) => Goal::Level(n.parse().expect("a level")),
        Some(("activity", rows)) => Goal::Activity(rows.split('/').map(|r| r.parse().expect("an activity")).collect()),
        Some(("salvage", kind)) => Goal::Salvage(kind),
        Some(("kill", which)) => Goal::Kill(kills(which)),
        Some(("equip", kind)) => Goal::Equip { weapon: kind == "weapon" },
        None if text == "bounty" => Goal::Bounty,
        None if text == "-" => Goal::Unknown,
        _ => panic!("goal {text:?}"),
    }
}

fn held(item: usize) -> Option<&'static Held> {
    static T: OnceLock<HashMap<usize, Held>> = OnceLock::new();
    T.get_or_init(|| {
        table(include_str!("../../analysis/ps4-0133/investment/quest_items.tsv"))
            .map(|c| (c[0].parse().expect("an item"), Held {
                all: c[1] == "1",
                by_itself: c[2] == "1",
                targets: c[3].split(',').map(|n| n.parse().expect("a target")).collect(),
                goals: c[4].split(',').map(goal).collect(),
                rewards: pairs(c[5]),
            }))
            .collect()
    }).get(&item)
}

/// The step's item that a vendor's conversation ends.
fn talk(vendor: i64, conversation: i64) -> Option<usize> {
    static T: OnceLock<HashMap<(i64, i64), usize>> = OnceLock::new();
    T.get_or_init(|| {
        table(include_str!("../../analysis/ps4-0133/investment/quest_talks.tsv"))
            .map(|c| ((c[0].parse().expect("a vendor"), c[1].parse().expect("a conversation")), c[2].parse().expect("an item")))
            .collect()
    }).get(&(vendor, conversation)).copied()
}

/// The quest lines by their own item's index.
pub fn lines() -> &'static HashMap<usize, Line> {
    static T: OnceLock<HashMap<usize, Line>> = OnceLock::new();
    T.get_or_init(|| {
        table(include_str!("../../analysis/ps4-0133/investment/quests.tsv"))
            .map(|c| {
                let steps = c[3].split(',').map(|s| {
                    let (value, item) = s.split_once(':').expect("value:item");
                    (value.parse().expect("a value"), item.parse().expect("an item"))
                });
                (c[0].parse().expect("an item"), Line { counter: c[1].parse().expect("a counter"), abandoned: c[2].parse().expect("a flag"), steps: steps.collect(), rewards: pairs(c[4]) })
            })
            .collect()
    })
}

/// The quest a vendor's conversation offers.
fn offered(vendor: i64, conversation: i64) -> Option<(&'static Line, i64)> {
    static T: OnceLock<HashMap<(i64, i64), (usize, i64)>> = OnceLock::new();
    let offers = T.get_or_init(|| {
        table(include_str!("../../analysis/ps4-0133/investment/quest_offers.tsv"))
            .map(|c| {
                let n = |i: usize| c[i].parse::<i64>().expect("a number");
                ((n(0), n(1)), (n(2) as usize, n(3)))
            })
            .collect()
    });
    offers.get(&(vendor, conversation)).map(|(quest, answers)| (&lines()[quest], *answers))
}

fn index_of(item: &crate::account::Item) -> usize {
    crate::gear::by_hash(item.hash).map_or(usize::MAX, |r| r.index as usize)
}

/// The line an item is a step of, and which.
fn step_of(item: usize) -> Option<(&'static Line, usize)> {
    static T: OnceLock<HashMap<usize, (usize, usize)>> = OnceLock::new();
    T.get_or_init(|| lines().iter().flat_map(|(q, l)| l.steps.iter().enumerate().map(|(n, s)| (s.1, (*q, n)))).collect())
        .get(&item).map(|&(q, n)| (&lines()[&q], n))
}

/// How far each goal of a carried item is.
fn progress(ch: &Character, item: &crate::account::Item, held: &Held) -> Vec<i32> {
    let level = || crate::invest::level(ch).0 as i32;
    held.goals.iter().zip(&held.targets).enumerate().map(|(n, (goal, &target))| match goal {
        Goal::Level(l) if level() >= *l => target,
        _ => item.progress.get(n).copied().unwrap_or(0).min(target),
    }).collect()
}

/// 0026e1c0
fn met(ch: &Character, item: &crate::account::Item, held: &Held) -> bool {
    let mut each = progress(ch, item, held).into_iter().zip(&held.targets).map(|(have, want)| have >= *want);
    if held.all { each.all(|m| m) } else { each.any(|m| m) }
}

/// The goals' values an item object has (0x80801732 member 7: 8 x i32).
pub fn values(ch: Option<&Character>, item: &crate::account::Item) -> Option<Vec<i32>> {
    let held = held(index_of(item))?;
    let mut v = ch.map_or_else(|| item.progress.clone(), |ch| progress(ch, item, held));
    v.resize(8, 0);
    Some(v)
}

/// Answer a vendor: take or decline what it offers, or tell it what a step was about.
pub fn answer(on: &mut Work, vendor: i64, conversation: i64, reply: i64) -> Result<String, String> {
    let k = on.k;
    if let Some(item) = talk(vendor, conversation) {
        let mine = on.a.characters[k].items.iter_mut().find(|i| index_of(i) == item).ok_or("no such step at hand")?;
        mine.progress = held(item).ok_or("a step without goals")?.targets.clone();
        settle(on);
        return Ok(format!("told vendor {vendor} (conversation {conversation}), which ends item {item}"));
    }
    let (line, answers) = offered(vendor, conversation).ok_or_else(|| format!("conversation {conversation} of vendor {vendor} is about no quest the backend knows"))?;
    if !(0..answers).contains(&reply) {
        return Err(format!("no answer {reply}"));
    }
    let ch = &mut on.a.characters[k];
    if ch.counters.get(&line.counter).is_some_and(|v| *v != 0) {
        return Err("that quest has its answer".to_string());
    }
    let (value, item) = line.steps[0];
    ch.counters.insert(line.counter, value);
    ch.flags.insert(line.abandoned, if reply == 0 { 1 } else { 2 });
    if reply != 0 {
        return Ok(format!("declined the quest of vendor {vendor}, conversation {conversation}"));
    }
    on.receive(item, 1, 0, 0)?;
    settle(on);
    Ok(format!("took the quest of vendor {vendor}, conversation {conversation}: item {item}"))
}

/// The action of an item with goals: a bounty that is done is handed in, anything else is given up. None: it has none.
pub fn act(on: &mut Work, instance: i64) -> Option<Result<String, String>> {
    let k = on.k;
    let at = on.a.characters[k].items.iter().position(|i| i.id == instance)?;
    let index = index_of(&on.a.characters[k].items[at]);
    let held = held(index)?;
    if !held.by_itself && met(&on.a.characters[k], &on.a.characters[k].items[at], held) {
        complete(on, at);
        count(on, &Event::Bounty);
        settle(on);
        return Some(Ok(format!("handed in {index}")));
    }
    on.a.characters[k].items.remove(at);
    if let Some((line, _)) = step_of(index) {
        on.a.characters[k].flags.insert(line.abandoned, 2);
    }
    Some(Ok(format!("gave up {index}")))
}

/// Something happened: it counts for what the character carries.
pub fn count(on: &mut Work, event: &Event) {
    for item in &mut on.a.characters[on.k].items {
        let Some(held) = held(index_of(item)) else { continue };
        for (n, goal) in held.goals.iter().enumerate() {
            if let (Goal::Kill(k), Event::Died) = (goal, event) {
                // (one that is done stays done)
                if k.deathless && item.progress.get(n).is_some_and(|p| *p < held.targets[n]) {
                    item.progress[n] = 0;
                }
                streaks().lock().unwrap().remove(&(item.id, n));
                continue;
            }
            let row = |i: &usize| &crate::gear::items()[*i];
            let counts = match (goal, event) {
                (Goal::Activity(rows), Event::Completed(activity)) => rows.contains(activity),
                (Goal::Salvage(kind), Event::Dismantled(i)) => row(i).tier >= Some(3) && row(i).r#type.as_deref() == Some(*kind),
                (Goal::Equip { weapon }, Event::Equipped(i)) => row(i).slot.is_some_and(|s| if *weapon { (2..=4).contains(&s) } else { (7..=11).contains(&s) }),
                (Goal::Bounty, Event::Bounty) => true,
                (Goal::Kill(k), Event::Killed(kill, activity)) => {
                    k.which.iter().all(|w| w.is(kill, *activity)) && k.streak.is_none_or(|s| streak(item.id, n, s))
                }
                _ => false,
            };
            if counts {
                item.progress.resize(held.targets.len(), 0);
                item.progress[n] = (item.progress[n] + 1).min(held.targets[n]);
            }
        }
    }
}

/// The times of the last kills towards a goal that wants several in a short time, by item and goal. Not kept: a streak is seconds long.
type Streaks = std::sync::Mutex<HashMap<(i64, usize), Vec<std::time::Instant>>>;

fn streaks() -> &'static Streaks {
    static T: OnceLock<Streaks> = OnceLock::new();
    T.get_or_init(Default::default)
}

/// One more kill towards a streak: whether that makes it.
fn streak(item: i64, goal: usize, (n, seconds): (usize, i64)) -> bool {
    let mut all = streaks().lock().unwrap();
    let times = all.entry((item, goal)).or_default();
    times.retain(|t| t.elapsed().as_secs() < seconds as u64);
    times.push(std::time::Instant::now());
    let made = times.len() >= n;
    if made {
        times.clear();
    }
    made
}

/// The active character killed something, or died.
pub fn fought(kill: Option<KillReport>) {
    let counts = |i: &crate::account::Item| held(index_of(i)).is_some_and(|h| h.goals.iter().any(|g| matches!(g, Goal::Kill(_))));
    let at = crate::account::read(|a| a.active.filter(|id| a.characters.iter().any(|c| c.id == *id && c.items.iter().any(counts))));
    let Some(id) = at else { return };
    let activity = crate::rewards::current_activity(id).map_or(-1, |c| c.0);
    happened(Some(&kill.map_or(Event::Died, |k| Event::Killed(k, activity))));
    crate::invest::mark_profile_dirty();
}

/// End every step whose goals are met, and what that brings, until there is none (0026ea60).
pub fn settle(on: &mut Work) {
    // (each ends one item of a finite line; the bound is only against data that goes in circles)
    for _ in 0..64 {
        let ch = &on.a.characters[on.k];
        let done = ch.items.iter().position(|i| held(index_of(i)).is_some_and(|h| h.by_itself && met(ch, i, h)));
        let Some(at) = done else { return };
        complete(on, at);
    }
}

/// 0026ef30: the item goes, its rewards come, then its line's next step.
fn complete(on: &mut Work, at: usize) {
    let item = index_of(&on.a.characters[on.k].items.remove(at));
    let mut rewards = held(item).map(|h| h.rewards.clone()).unwrap_or_default();
    if let Some((line, n)) = step_of(item) {
        let next = line.steps.get(n + 1);
        let later: Vec<usize> = match next {
            Some(s) => held(s.1).map(|h| h.rewards.iter().map(|r| r.0).collect()).unwrap_or_default(),
            None => line.rewards.iter().map(|r| r.0).collect(),
        };
        // (shown again with what follows: paid there)
        rewards.retain(|(r, amount)| *amount != 0 || !later.contains(r) && !line.rewards.iter().any(|l| l.0 == *r));
        let ch = &mut on.a.characters[on.k];
        match next {
            Some(&(value, step)) => {
                ch.counters.insert(line.counter, value);
                if let Err(e) = on.receive(step, 1, 0, 0) {
                    tracing::warn!("quests: step {step} of counter {}: {e}", line.counter);
                    on.a.characters[on.k].flags.insert(line.abandoned, 2);  // (the kiosk has it)
                }
            }
            // The counter stays at the last step's value: no offer or conversation is up at it with the goal met.
            None => rewards.extend(&line.rewards),
        }
    }
    tracing::info!("quests: item {item} done");
    for (reward, amount) in rewards {
        match pay(on, reward, amount) {
            Ok(said) => tracing::info!("quests: item {item} pays {said}"),
            Err(e) => tracing::warn!("quests: item {item}: reward {reward} x{amount} not paid: {e}"),
        }
    }
}

/// **Placeholders**: how much, for a reward shown without an amount: what most bounties give of it.
const UNSTATED: [(usize, i32); 2] = [(EXPERIENCE, 2500), (LEGENDARY_MARKS, 10)];
const UNSTATED_REPUTATION: i32 = 50;
const EXPERIENCE: usize = 792;
const LEGENDARY_MARKS: usize = 4381;
/// Rewards that are standing with someone: the progression each goes to (Bungie's manifest names it): Vanguard, Crucible, Crota's Bane,
/// the Queen's Wrath, the House of Judgment, the Gunsmith, the Cryptarch, the Iron Banner.
const REPUTATION: [(usize, i16); 8] = [(796, 193), (790, 59), (2619, 4), (3626, 37), (3627, 237), (4382, 115), (788, 26), (789, 103)];
const WEAPONS: &[u8] = &[2, 3, 4];
const ARMOUR: &[u8] = &[7, 8, 9, 10];
const ANY: &[u8] = &[2, 3, 4, 7, 8, 9, 10];
/// Rewards that are gear of some kind: (items, slots, tier).
const GEAR: [(&[usize], &[u8], u8); 6] = [
    (&[756, 757, 760, 761, 762], ARMOUR, 3),
    (&[773, 774, 775], &[2], 3),
    (&[769, 770], &[3], 3),
    (&[767, 778], &[4], 3),
    (&[766, 3629], WEAPONS, 4),
    (&[784, 811, 812, 4380], ANY, 4),
];

fn pay(on: &mut Work, reward: usize, amount: i32) -> Result<String, String> {
    let row = &crate::gear::items()[reward];
    let name = row.name.as_deref().unwrap_or("?");
    if reward == EXPERIENCE {
        let xp = if amount > 0 { amount } else { UNSTATED[0].1 };
        crate::rewards::grant_with(on.a, on.k, crate::rewards::COMBAT_XP, xp, on.state).ok_or("no grant")?;
        return Ok(format!("{xp} experience"));
    }
    if let Some(&(_, progression)) = REPUTATION.iter().find(|r| r.0 == reward) {
        let points = if amount > 0 { amount } else { UNSTATED_REPUTATION };
        crate::rewards::grant_progression(on.a, on.k, progression, points, on.state).ok_or("no such standing")?;
        return Ok(format!("{points} {name}"));
    }
    if let Some((_, slots, tier)) = GEAR.iter().find(|g| g.0.contains(&reward)) {
        for _ in 0..amount.max(1) {
            on.gear(slots, *tier)?;
        }
        return Ok(format!("{name} x{}", amount.max(1)));
    }
    // an entry that only shows a thing (sections 18 and 19) stands for the one of its name
    let shown = |r: &crate::gear::Item| matches!(r.bucket, 18 | 19);
    let real = if shown(row) {
        crate::gear::items().iter().find(|r| r.name == row.name && r.name.is_some() && !shown(r)).ok_or_else(|| format!("what {name} is is not known"))?
    } else {
        row
    };
    let n = if amount > 0 { amount } else { UNSTATED.iter().find(|u| u.0 == reward).map_or(1, |u| u.1) };
    on.receive(real.index as usize, n, 0, 0)?;
    Ok(format!("{name} x{n}"))
}

/// Something happened to the active character: what counts it does, and what is met by now ends (None: its level rose).
pub fn happened(event: Option<&Event>) {
    let done = crate::loot::with_active(|a, k, state, offset| {
        let mut on = Work { a, k, state, offset, now: crate::invest::server_time() };
        if let Some(event) = event {
            count(&mut on, event);
        }
        settle(&mut on);
        Ok(())
    });
    if let Err(e) = done {
        tracing::warn!("quests: {e}");
    }
}

/// The quest counter that a carried item stands for, and its value: the step the item is.
pub fn carried(item: &crate::account::Item) -> Option<(i32, i32)> {
    step_of(index_of(item)).map(|(line, n)| (line.counter, line.steps[n].0))
}

/// A step's item came back from the kiosk: the quest goes on from there.
pub fn reclaimed(ch: &mut Character, item: usize) {
    let of = lines().values().find_map(|l| l.steps.iter().find(|s| s.1 == item).map(|s| (l, s.0)));
    if let Some((line, value)) = of {
        ch.counters.insert(line.counter, value);
        ch.flags.insert(line.abandoned, 1);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Every quest whose goals the backend knows goes from its first step to its end.
    #[test]
    fn quests_run_to_their_end() {
        let talks: HashMap<usize, (i64, i64)> = table(include_str!("../../analysis/ps4-0133/investment/quest_talks.tsv"))
            .map(|c| (c[2].parse().unwrap(), (c[0].parse().unwrap(), c[1].parse().unwrap()))).collect();
        let _store = crate::account::test_store();
        let mut finished = 0;
        crate::account::as_player("Ann", || {
            crate::invest::new_character(String::new());
            assert!(crate::invest::select_character(crate::account::characters()[0].id));
            // (past the prologue: until then a character stays at level 2)
            crate::account::with(|a| { a.characters[0].flags.insert(2867, 2); });
            for (quest, line) in lines() {
                let known = |i: usize| talks.contains_key(&i) || held(i).unwrap().goals.iter().all(|g| !matches!(g, Goal::Unknown));
                if !line.steps.iter().all(|s| known(s.1)) {
                    continue;
                }
                let end = crate::loot::with_active(|a, k, state, offset| {
                    let worn: Vec<_> = a.characters[k].items.iter().filter(|i| i.equipped).cloned().collect();
                    a.characters[k].items = worn;
                    let mut on = Work { a, k, state, offset, now: 1 };
                    on.a.characters[k].counters.insert(line.counter, line.steps[0].0);
                    on.receive(line.steps[0].1, 1, 0, 0)?;
                    crate::rewards::grant_with(on.a, k, crate::rewards::COMBAT_XP, 400000, state).ok_or("xp")?;
                    settle(&mut on);
                    for _ in 0..200 {
                        let Some(at) = on.a.characters[k].items.iter().map(index_of).find(|i| line.steps.iter().any(|s| s.1 == *i)) else { break };
                        if let Some((v, c)) = talks.get(&at) {
                            answer(&mut on, *v, *c, 0)?;
                            continue;
                        }
                        for g in &held(at).unwrap().goals {
                            let type_of = |t: &str| crate::gear::items().iter().position(|r| r.r#type.as_deref() == Some(t) && r.tier == Some(3)).unwrap();
                            let slot = |s: u8| crate::gear::items().iter().position(|r| r.slot == Some(s)).unwrap();
                            count(&mut on, &match g {
                                Goal::Activity(rows) => Event::Completed(*rows.iter().next().unwrap()),
                                Goal::Salvage(t) => Event::Dismantled(type_of(t)),
                                Goal::Equip { weapon } => Event::Equipped(slot(if *weapon { 2 } else { 7 })),
                                Goal::Bounty => Event::Bounty,
                                Goal::Kill(_) => {
                                    let item = on.a.characters[k].items.iter_mut().find(|i| index_of(i) == at).unwrap();
                                    item.progress = held(at).unwrap().targets.clone();
                                    continue;
                                }
                                Goal::Level(_) | Goal::Unknown => continue,
                            });
                        }
                        settle(&mut on);
                    }
                    let left = on.a.characters[k].items.iter().map(index_of).any(|i| line.steps.iter().any(|s| s.1 == i));
                    Ok((left, on.a.characters[k].counters[&line.counter]))
                }).unwrap();
                assert_eq!(end, (false, line.steps.last().unwrap().0), "quest {quest}");
                finished += 1;
            }
        }).unwrap();
        assert!(finished >= 26, "{finished}");
    }

    #[test]
    fn kills_count_by_what_did_it_and_to_whom() {
        let tag = crate::ah::tag_hash;
        let kill = |how: &[u32], element, victim: &[&str]| KillReport {
            by_combatant: false, of_player: false, element, killer: 0, victim: 0, how: how.to_vec(), killer_tags: vec![],
            victim_tags: victim.iter().map(|v| tag(v)).collect(),
        };
        let counts = |goal: &'static str, k: &KillReport| kills(goal).which.iter().all(|w| w.is(k, 93));
        let (grenade, scout) = (tags_of("grenade")[27], tags_of("scout_rifle")[0]);
        let k = kill(&[grenade, tag("burn")], 3, &["dreg"]);
        for (goal, does) in [("how=grenade", true), ("how=super|grenade|melee", true), ("how=melee", false), ("element=solar", true), ("element=solar+weapon", false),
                             ("victim=fallen", true), ("victim=hive", false), ("victim=fallen+victim=major", false), ("victim=fallen+in=92/93", true), ("in=92", false)] {
            assert_eq!(counts(goal, &k), does, "{goal}");
        }
        let k = kill(&[scout, tag("precision")], 3, &["dreg", "taken"]);
        assert!(counts("how=precision", &k) && counts("element=solar+weapon", &k) && counts("victim=taken", &k) && !counts("victim=fallen", &k));
        // Fast: 5 kills within 3 seconds; and every goal of the table can be read
        assert_eq!((0..11).filter(|_| streak(-1, 0, (5, 3))).count(), 2);
        held(0);
    }

    /// Kills go to the bounty at hand, and it is handed in when it has them all; a death starts those over that say so.
    #[test]
    fn a_bounty_counts_kills() {
        let _store = crate::account::test_store();
        crate::account::as_player("Ann", || {
            crate::invest::new_character(String::new());
            assert!(crate::invest::select_character(crate::account::characters()[0].id));
            let find = |goal: &str, n: i32| table(include_str!("../../analysis/ps4-0133/investment/quest_items.tsv"))
                .find(|c| c[4] == goal && c[3] == n.to_string() && c[2] == "0").unwrap()[0].parse::<usize>().unwrap();
            let (any, deathless) = (find("kill:how=grenade", 20), find("kill:deathless+how=melee", 20));
            crate::loot::with_active(|a, k, state, offset| {
                let mut on = Work { a, k, state, offset, now: 1 };
                on.receive(any, 1, 0, 0)?;
                on.receive(deathless, 1, 0, 0)
            }).unwrap();
            let kill = |how: &str| fought(Some(KillReport { by_combatant: false, of_player: false, element: 1, killer: 0, victim: 0,
                                                            how: vec![tags_of(how)[0]], killer_tags: vec![], victim_tags: vec![] }));
            let have = || crate::account::read(|a| a.characters[0].items.iter().filter(|i| !i.progress.is_empty()).map(|i| i.progress[0]).collect::<Vec<_>>());
            (0..19).for_each(|_| { kill("grenade"); kill("melee"); });
            assert_eq!(have(), [19, 19]);
            fought(None);
            assert_eq!(have(), [19, 0]);
            (0..5).for_each(|_| kill("grenade"));
            assert_eq!(have(), [20, 0]);
            crate::loot::with_active(|a, k, state, offset| {
                let id = a.characters[k].items.iter().find(|i| index_of(i) == any).unwrap().id;
                let mut on = Work { a, k, state, offset, now: 1 };
                assert!(act(&mut on, id).unwrap()?.contains("handed in"));
                Ok(())
            }).unwrap();
        }).unwrap();
    }

    #[test]
    fn bounty_hunter_pays_once_and_a_bounty_counts_for_it() {
        let _store = crate::account::test_store();
        crate::account::as_player("Ann", || {
            crate::invest::new_character(String::new());
            assert!(crate::invest::select_character(crate::account::characters()[0].id));
            // (past the prologue: until then a character stays at level 2)
            crate::account::with(|a| { a.characters[0].flags.insert(2867, 2); });
            crate::loot::with_active(|a, k, state, offset| {
                let xp = |c: &Character| c.records.iter().find(|r| r.progression == crate::progression::definitions().level_progression).map_or(0, |r| r.total);
                let standing = |c: &Character| c.records.iter().find(|r| r.progression == 193).map_or(0, |r| r.total);
                let mut on = Work { a, k, state, offset, now: 1 };
                answer(&mut on, 7, 1, 0)?;
                // Shining Light: 30 Super kills; 2500 experience, 50 Vanguard reputation
                on.receive(7622, 1, 0, 0)?;
                let (x0, id) = (xp(&on.a.characters[k]), on.a.characters[k].items.last().unwrap().id);
                on.a.characters[k].items.last_mut().unwrap().progress = vec![30];
                act(&mut on, id).unwrap()?;
                let ch = &on.a.characters[k];
                assert_eq!((xp(ch) - x0, standing(ch), ch.counters[&747]), (2500, 50, 200));
                assert!(ch.items.iter().any(|i| index_of(i) == 7823) && !ch.items.iter().any(|i| index_of(i) == 7822));
                answer(&mut on, 7, 0, 0)?;
                let ch = &on.a.characters[k];
                assert_eq!((xp(ch) - x0, standing(ch), ch.counters[&747]), (5000, 100, 200));
                assert!(answer(&mut on, 7, 0, 0).is_err());
                // one given up is the kiosk's
                on.receive(7825, 1, 0, 0)?;
                let id = on.a.characters[k].items.last().unwrap().id;
                act(&mut on, id).unwrap()?;
                assert_eq!(on.a.characters[k].flags.get(&7598), Some(&2));
                Ok(())
            }).unwrap();
        }).unwrap();
    }

    #[test]
    fn every_offer_is_of_a_line_whose_first_step_is_an_item() {
        assert_eq!(lines().len(), 130);
        for l in lines().values() {
            assert!(l.steps.windows(2).all(|s| s[0].0 < s[1].0) && l.steps[0].0 > 0);
            assert!(crate::invest::counter_slot(l.counter).is_some());
            // (37: the Quests section)
            assert!(l.steps.iter().all(|s| crate::gear::items()[s.1].bucket == 37), "{:?}", l.steps);
        }
        let (line, answers) = offered(7, 1).unwrap();
        assert_eq!((line.counter, line.abandoned, answers), (747, 7597, 2));
        assert_eq!(line.steps, [(100, 7822), (200, 7823)]);
    }
}
