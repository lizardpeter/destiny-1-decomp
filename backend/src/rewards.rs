//! Rewards the backend pays: progression grants on the active character, its items and the
//! account, through the client's own grant code (progression.rs), then pushed back to the client.
//!
//! What a reward is worth is server data the client packages do not carry (docs/investment.md,
//! "What the client packages lack"): reward bundles (root +0x3f8), loot tables (+0x3e8) and the
//! activities' incident reward entries (+0x3c8, read through definitions manager +0x4a8 by
//! `0027a430`). Which progressions an amount reaches is the client's data: combat experience is
//! grant category 114 (character level, prestige and display xp, the base item level, and every
//! weapon, armour, ghost and subclass progression of the items listed in the grant), the
//! category whose rows match a kill's grant.
//!
//! The unlock flags the grant's policies test (level caps, xp multipliers) are those the
//! backend sets (invest::flag_settings) and the release schedule at the server time (scope 12
//! of 0x28BC60: root +0x518 rows `{i16 flag, i16 state, i64 time}`, in order). Not modelled:
//! the weekly rotations scope 12 also runs (`0028d5e0`), the flags the client derives from
//! progression records (scope 8) and items (scope 10), and the unlock counters; no level cap or
//! multiplier of category 114 reads a counter.

use crate::progression::{self, Event, ItemProgress, Owner, Record, Snapshot, Unlocks};

/// Grant category 114 (hash 9ac9edfd): combat experience.
pub const COMBAT_XP: usize = 114;

/// What the activity host reports to the reward code (ah.rs calls activity_event).
#[derive(Debug, Clone, Copy, PartialEq)]
pub enum ActivityEvent {
    /// the player killed a combatant (its hash; 0 when the host does not know it)
    Kill { combatant: u32 },
    /// the activity completed (its row in the activity table)
    Completed { activity: i32 },
}

/// Combat experience for a kill. PLACEHOLDER: Bungie's amounts are server data that neither the
/// client packages nor the public manifest carry (docs/investment.md, "What the client packages
/// lack"; docs/bungie-manifest.md); the owner chose substitute values for testing.
pub const PLACEHOLDER_KILL_XP: i32 = 50;
/// Combat experience for completing an activity. PLACEHOLDER, as PLACEHOLDER_KILL_XP.
pub const PLACEHOLDER_COMPLETION_XP: i32 = 2500;

/// Glimmer for completing an activity. PLACEHOLDER, as PLACEHOLDER_KILL_XP.
pub const PLACEHOLDER_COMPLETION_GLIMMER: i32 = 250;
/// Glimmer's item hash (bucket 31: one entry of the account's list, inventory.rs).
pub const GLIMMER: u32 = 3159615086;

/// The combat experience an event is worth (placeholder values).
pub fn combat_xp(e: ActivityEvent) -> i32 {
    match e {
        ActivityEvent::Kill { .. } => PLACEHOLDER_KILL_XP,
        ActivityEvent::Completed { .. } => PLACEHOLDER_COMPLETION_XP,
    }
}

/// Pay an activity event to the active character (grant_active, combat experience) and mark the
/// profile for pushing. None: no active character, or the grant would have trapped.
/// A completion also drops gear (drops::completion_drop, placeholder pick).
pub fn activity_event(e: ActivityEvent) -> Option<Granted> {
    if let ActivityEvent::Completed { activity } = e {
        set_current(activity, true);
        match drop_active(activity) {
            Ok(Some(id)) => {
                tracing::info!("rewards: {e:?}: item {id} dropped");
                crate::invest::mark_profile_dirty();
            }
            Ok(None) => {}
            Err(err) => tracing::warn!("rewards: {e:?}: no drop: {err}"),
        }
        match complete_activity(activity) {
            Some(f) => tracing::info!("rewards: {e:?}: completion flag {f} set"),
            None => tracing::info!("rewards: {e:?}: no completion flag"),
        }
        let paid = pay_glimmer(PLACEHOLDER_COMPLETION_GLIMMER);
        tracing::info!("rewards: {e:?}: {paid} glimmer");
        crate::invest::mark_profile_dirty();
    }
    let amount = combat_xp(e);
    let g = grant_active(COMBAT_XP, amount)?;
    tracing::info!("rewards: {e:?}: {amount} combat xp to character {}: level {} -> {}", g.character, g.level_before, g.level_after);
    match e {
        ActivityEvent::Completed { activity } => crate::quests::happened(Some(&crate::quests::Event::Completed(activity))),
        ActivityEvent::Kill { .. } if g.level_after != g.level_before => crate::quests::happened(None),
        ActivityEvent::Kill { .. } => {}
    }
    crate::invest::mark_profile_dirty();
    Some(g)
}

/// The completion drop for the active character, kept with its items. The generator is seeded
/// from the server time and the account's item count (placeholder: Bungie's is not known).
fn drop_active(activity: i32) -> Result<Option<i64>, String> {
    let Some(active) = crate::account::read(|a| a.active.and_then(|id| a.characters.iter().find(|c| c.id == id).cloned())) else {
        return Ok(None);
    };
    let time = crate::invest::server_time();
    let state = unlock_state(&crate::invest::flag_settings(Some(&active)), time);
    let offset = crate::account::id_offset();
    crate::account::with(|a| {
        let Some(k) = a.characters.iter().position(|c| c.id == active.id) else { return Ok(None) };
        let mut rng = time as u32 ^ (a.items_created as u32).wrapping_mul(0x9e3779b9);
        let item = crate::drops::completion_drop(a, offset, k, activity, &state, &mut rng)?;
        Ok(item.map(|(it, place)| {
            let id = it.id;
            match place {
                crate::drops::Place::Carried => a.characters[k].items.push(it),
                crate::drops::Place::LostItems => {
                    tracing::info!("rewards: item {id} goes to Lost Items: its section is full");
                    a.characters[k].lost_items.push(it)
                }
            }
            id
        }))
    })
}

/// The activity the active character is in, and whether it has completed it: the profile's member 6 (`0x808017B9`). The
/// client tells by it what comes next: when `completed` goes from 0 to 1 it picks the story's next activity (after A
/// Guardian Rises the reveal of the Traveler), and after a cinematic it goes there once the profile names no activity.
/// The live host: named and not completed at the join, completed with the rewards, none in the push that answers the
/// client's next 0x68 (D1 Reimagined's captures: ps4-56578-reveal-tower-2026-11-08.md).
pub fn current_activity(character: i64) -> Option<(i32, bool)> {
    crate::account::transient(|a| a.activity.filter(|c| c.0 == character).map(|c| (c.1, c.2)))
}

fn set_current(activity: i32, completed: bool) {
    crate::account::transient(|a| {
        let Some(id) = a.active else { return };
        let now = (id, activity, completed);
        if a.activity.replace(now) != Some(now) {
            a.profile_dirty = true;
        }
    });
}

/// The player is in the activity.
pub fn activity_started(activity: i32) {
    set_current(activity, false);
}

/// The client asks what comes after an activity (0x68): one that is completed is the character's no longer.
pub fn activity_left() {
    crate::account::transient(|a| {
        if matches!(a.activity, Some((id, _, true)) if Some(id) == a.active) {
            a.activity = None;
            a.profile_dirty = true;
        }
    });
}

/// A Guardian Rises, the prologue (Bungie's manifest hash).
pub const PROLOGUE: u32 = 1846390409;

/// What finishing the opening story sets (also what the import gives a character past level 1):
/// the character's 2838 false (it no longer holds the character in the prologue), the account's
/// 836 true (false gates the prologue) and the veteran flags (98 un-hides the story missions;
/// invest::VETERAN_FLAGS). The flags' effects are traced in the client (invest.rs); that the
/// servers set exactly these on the prologue's completion is our reading of them.
pub(crate) fn past_the_prologue(account_flags: &mut std::collections::BTreeMap<i32, i64>, ch: &mut crate::account::Character) {
    ch.flags.insert(crate::invest::NEW_CHARACTER_FLAG, 1);
    account_flags.insert(crate::invest::PROLOGUE_DONE_FLAG, 2);
    for &f in crate::invest::VETERAN_FLAGS {
        account_flags.insert(f as i32, 2);
    }
}

/// The reveal of the Traveler, the cinematic after A Guardian Rises that ends in the Tower.
const REVEAL: u32 = 1856964953;
/// Hangar Stakes, The Taken King's cinematic in the Tower, and Cayde's Stash, the mission after it.
const HANGAR_STAKES: u32 = 252347595;
const CAYDES_STASH: u32 = 579700969;

/// Whether an imported character lacks what Bungie.net does not report: it is past the prologue without having finished
/// it. (One that plays the prologue here gets its completion flag with the rest, `complete_activity`.)
pub(crate) fn lacks_unreported(ch: &crate::account::Character) -> bool {
    let done = |hash| crate::bungie::completion_flag(hash).is_some_and(|f| ch.flags.get(&(f as i32)) == Some(&2));
    ch.flags.get(&crate::invest::NEW_CHARACTER_FLAG) == Some(&1) && !done(PROLOGUE) && !done(REVEAL)
}

/// The completions Bungie.net leaves out of an imported character past the prologue, set because of what it has done
/// since: the prologue and the reveal of the Traveler, without which the Director locks the Tower, and Hangar Stakes for
/// one that finished Cayde's Stash, without which it hides the Tower (B0377).
pub(crate) fn finish_unreported(ch: &mut crate::account::Character) {
    let flag = |hash| crate::bungie::completion_flag(hash).map(|f| f as i32);
    let stash = flag(CAYDES_STASH).is_some_and(|f| ch.flags.get(&f) == Some(&2));
    for hash in [PROLOGUE, REVEAL].into_iter().chain(stash.then_some(HANGAR_STAKES)) {
        if let Some(f) = flag(hash) {
            ch.flags.insert(f, 2);
        }
    }
}

/// Mark activity `activity` (its row) completed for the active character: its completion flag
/// (Bungie's manifest, by hash in the client's flag storage; always a character flag) true, which
/// is what the Director's nodes test (docs/investment.md, "The Director's nodes"); the prologue
/// also takes the character past the opening story. Returns the flag set, if any.
pub fn complete_activity(activity: i32) -> Option<i64> {
    let hash = crate::drops::activity_hash(activity)?;
    let flag = crate::bungie::completion_flag(hash);
    crate::account::with(|a| {
        let active = a.active?;
        let k = a.characters.iter().position(|c| c.id == active)?;
        if let Some(f) = flag {
            a.characters[k].flags.insert(f as i32, 2);
        }
        if hash == PROLOGUE {
            past_the_prologue(&mut a.flags, &mut a.characters[k]);
        }
        Some(())
    })?;
    flag
}

/// Add Glimmer to the account's list (up to its stack's room). Returns what fitted.
pub fn pay_glimmer(amount: i32) -> i32 {
    let offset = crate::account::id_offset();
    crate::account::with(|a| {
        let mut vault = std::mem::take(&mut a.vault);
        let paid = crate::inventory::add_stack(&mut vault, || crate::account::new_item(a, offset, GLIMMER), GLIMMER, amount);
        a.vault = vault;
        paid
    })
}

/// The Vanguard's standing (Bungie's manifest names it).
const VANGUARD: i16 = 193;

/// Pay a patrol's mission to the active character; what it is worth the scripts say. False: there is nobody to pay.
pub fn patrol_mission(reputation: i32, glimmer: i32, xp: i32) -> bool {
    let standing = crate::loot::with_active(|a, k, state, _| grant_progression(a, k, VANGUARD, reputation, state).ok_or("no such standing".to_string()));
    if let Err(e) = &standing {
        tracing::warn!("rewards: patrol mission: no reputation: {e}");
    }
    pay_glimmer(glimmer);
    let paid = grant_active(COMBAT_XP, xp);
    crate::quests::happened(None);
    crate::invest::mark_profile_dirty();
    standing.is_ok() && paid.is_some()
}

/// The release schedule (root +0x518): flag, state (1 false, 2 true), from this Unix time.
fn schedule() -> &'static [(i16, i16, i64)] {
    use std::sync::OnceLock;
    static S: OnceLock<Vec<(i16, i16, i64)>> = OnceLock::new();
    S.get_or_init(|| {
        let tag = progression::tag(0x518);
        let (n, s) = progression::tag_array(tag, 8);
        (0..n.max(0) as usize)
            .map(|i| (progression::i16_at(tag, s + 16 * i), progression::i16_at(tag, s + 16 * i + 2), progression::i64_at(tag, s + 16 * i + 8)))
            .collect()
    })
}

/// The unlock state a grant sees: the backend's flag settings first (stored and override
/// scopes; the client's merge keeps the first non-zero value), then the schedule at `time`.
pub fn unlock_state(settings: &[(i64, i64)], time: i64) -> Unlocks {
    let mut u = Unlocks::default();
    for &(flag, state) in settings {
        if let Some(b) = u.flags.get_mut(flag as usize) {
            *b = state as u8;
        }
    }
    let mut scheduled = vec![0u8; u.flags.len()];
    for &(flag, state, from) in schedule() {
        if from <= time {
            if let Some(b) = scheduled.get_mut(flag as u16 as usize) {
                *b = state as u8;
            }
        }
    }
    for (b, s) in u.flags.iter_mut().zip(scheduled) {
        if *b == 0 {
            *b = s;
        }
    }
    u
}

/// What a grant did to the active character.
#[derive(Debug, PartialEq)]
pub struct Granted {
    pub character: i64,
    pub level_before: i32,
    pub level_after: i32,
    pub events: Vec<Event>,
}

/// Apply `amount` of grant category `category` to the account's active character, listing its
/// equipped items (combat experience goes to what the character has equipped), and save the
/// records. None: no active character, or the client would have trapped in an expression (the
/// records stay as they were).
pub fn grant_active(category: usize, amount: i32) -> Option<Granted> {
    let active = crate::account::read(|a| a.active.and_then(|id| a.characters.iter().find(|c| c.id == id).cloned()))?;
    let state = unlock_state(&crate::invest::flag_settings(Some(&active)), crate::invest::server_time());
    crate::account::with(|a| {
        let ch = a.characters.iter_mut().find(|c| c.id == active.id)?;
        let mut account = std::mem::take(&mut a.records);
        let r = grant(&mut account, ch, category, amount, &state);
        a.records = account;
        r
    })
}

/// A grant to character `k` of an account at hand (inside account::with).
pub fn grant_with(a: &mut crate::account::Account, k: usize, category: usize, amount: i32, state: &Unlocks) -> Option<Granted> {
    let mut account = std::mem::take(&mut a.records);
    let r = grant(&mut account, &mut a.characters[k], category, amount, state);
    a.records = account;
    r
}

/// Points for one progression of character `k`, e.g. its standing with the Vanguard: a category of just that one. A
/// character that has no record of it yet gets one.
pub fn grant_progression(a: &mut crate::account::Account, k: usize, progression: i16, amount: i32, state: &Unlocks) -> Option<Granted> {
    progression::definitions().progression(progression)?;
    let ch = &mut a.characters[k];
    if !ch.records.iter().any(|r| r.progression == progression) {
        ch.records.push(Record { total: 0, accumulator_a: 0, accumulator_b: 0, progression });
    }
    let only = progression::GrantCategory { hash: 0, all_items: false, progressions: vec![progression], counters: vec![] };
    let mut account = std::mem::take(&mut a.records);
    let r = grant_to(&mut account, &mut a.characters[k], &only, amount, state);
    a.records = account;
    r
}

/// The grant itself, on the records of an account (its list of account-scope records) and a
/// character.
pub fn grant(
    account: &mut Vec<Record>,
    ch: &mut crate::account::Character,
    category: usize,
    amount: i32,
    state: &Unlocks,
) -> Option<Granted> {
    grant_to(account, ch, progression::definitions().categories.get(category)?, amount, state)
}

fn grant_to(account: &mut Vec<Record>, ch: &mut crate::account::Character, category: &progression::GrantCategory, amount: i32, state: &Unlocks) -> Option<Granted> {
    let defs = progression::definitions();
    // the account's records at their definition's account slot, as the client keeps them
    let mut slots = vec![Record { total: 0, accumulator_a: 0, accumulator_b: 0, progression: -1 }; 127];
    for r in account.iter() {
        if let Some(s) = defs.progression(r.progression).map(|d| d.account_slot as usize).filter(|&s| s < slots.len()) {
            slots[s] = r.clone();
        }
    }
    let mut records = ch.records.clone();
    let mut items: Vec<ItemProgress> = ch
        .items
        .iter()
        .filter_map(|i| i.record.clone().map(|record| ItemProgress { id: i.id as u64, equipped: i.equipped, record }))
        .collect();
    let snapshot = Snapshot { items: ch.items.iter().filter(|i| i.equipped).map(|i| i.id as u64).collect(), budgets: Vec::new() };
    let mut events = Vec::new();
    let mut owner = Owner { account: &mut slots, character: &mut records, items: &mut items };
    progression::grant_category(defs, category, &mut owner, &snapshot, state, amount, &mut events).ok()?;
    let level_before = progression::character_level(defs, &ch.records);
    ch.records = records;
    for p in items {
        if let Some(item) = ch.items.iter_mut().find(|i| i.id as u64 == p.id) {
            item.record = Some(p.record);
        }
    }
    for r in account.iter_mut() {
        if let Some(s) = defs.progression(r.progression).map(|d| d.account_slot as usize).filter(|&s| s < slots.len()) {
            *r = slots[s].clone();
        }
    }
    Some(Granted { character: ch.id, level_before, level_after: progression::character_level(defs, &ch.records), events })
}

#[cfg(test)]
mod tests {
    use super::*;

    fn flag(u: &Unlocks, f: usize) -> u8 {
        u.flags[f]
    }

    #[test]
    fn schedule_at_time() {
        // The Taken King (435, 434) on 2015-09-15 17:00 UTC; 430 true from House of Wolves
        // (2015-05-19) and false again with The Taken King
        let before = unlock_state(&[], 1442307599);
        let after = unlock_state(&[], 1442307600);
        assert_eq!((flag(&before, 435), flag(&before, 430)), (0, 2));
        assert_eq!((flag(&after, 435), flag(&after, 430), flag(&after, 434)), (2, 1, 2));
        // a flag the backend sets wins over the schedule
        assert_eq!(flag(&unlock_state(&[(435, 1)], 1442307600), 435), 1);
        assert_eq!(schedule().len(), 8476);
    }

    fn new_character(level_total: i32) -> crate::account::Character {
        let defs = progression::definitions();
        let mut ch: crate::account::Character = serde_json::from_str(r#"{"id": 7, "creation": ""}"#).unwrap();
        ch.records.push(Record { total: level_total, accumulator_a: 0, accumulator_b: 0, progression: defs.level_progression });
        ch
    }

    #[test]
    fn combat_xp_levels() {
        let defs = progression::definitions();
        assert_eq!(defs.categories[COMBAT_XP].hash, 0x9ac9edfd);
        let level_after = |flags: &[(i64, i64)], amount: i32| {
            let mut ch = new_character(0);
            let g = grant(&mut Vec::new(), &mut ch, COMBAT_XP, amount, &unlock_state(flags, 1500000000)).unwrap();
            assert_eq!(g.level_before, 1);
            g
        };
        // a new character after The Taken King, owning it (5021), The Dark Below (2668) and past
        // character flag 2867: the level table's costs are 0, 900, 4100, 5000, ...; 10,000 xp
        // make level 4
        let owned = [(5021, 2), (2668, 2), (2867, 2)];
        let g = level_after(&owned, 10_000);
        assert_eq!(g.level_after, 4);
        assert!(g.events.iter().any(|e| matches!(e, Event::RankReached { progression: 117, rank: 3 })));
        // without 2867 a policy (rank 2 on, multiplier 0) holds the level at 2
        assert_eq!(level_after(&[(5021, 2), (2668, 2)], 10_000).level_after, 2);
        // the level caps: 40 with The Taken King, 34 without it (5021 false), 7 without The
        // Dark Below either (2668 false)
        assert_eq!(level_after(&owned, i32::MAX / 4).level_after, 40);
        assert_eq!(level_after(&[(5021, 1), (2668, 2), (2867, 2)], i32::MAX / 4).level_after, 34);
        assert_eq!(level_after(&[(5021, 1), (2668, 1), (2867, 2)], i32::MAX / 4).level_after, 7);
        // the items it lists (the equipped ones) get the same experience on their own
        // progression; an item in the inventory gets none
        let rifle = *progression::index_by_hash(defs).get(&19601097).expect("weapon_rare_auto_rifle") as i16;
        let mut ch = new_character(0);
        for (id, equipped) in [(1, true), (2, false)] {
            let mut item: crate::account::Item = serde_json::from_value(serde_json::json!({"id": id, "hash": 1})).unwrap();
            item.equipped = equipped;
            item.record = Some(Record { total: 0, accumulator_a: 0, accumulator_b: 0, progression: rifle });
            ch.items.push(item);
        }
        let mut account = vec![];
        grant(&mut account, &mut ch, COMBAT_XP, 1000, &unlock_state(&owned, 1500000000)).unwrap();
        let totals: Vec<i32> = ch.items.iter().map(|i| i.record.as_ref().unwrap().total).collect();
        assert_eq!(totals, [1000, 0]);
    }

    /// The placeholder amounts on a new character: a kill keeps it at level 1, a completion
    /// makes level 2 (the level table's second step costs 900, the third 4,100).
    #[test]
    fn activity_events_pay_combat_xp() {
        let owned = unlock_state(&[(5021, 2), (2668, 2), (2867, 2)], 1500000000);
        let level = |e: ActivityEvent| {
            let mut ch = new_character(0);
            grant(&mut Vec::new(), &mut ch, COMBAT_XP, combat_xp(e), &owned).unwrap().level_after
        };
        assert_eq!(combat_xp(ActivityEvent::Kill { combatant: 0 }), PLACEHOLDER_KILL_XP);
        assert_eq!(level(ActivityEvent::Kill { combatant: 0 }), 1);
        assert_eq!(level(ActivityEvent::Completed { activity: 0 }), 2);
    }

    #[test]
    fn activities_are_per_player_even_with_the_same_character_id() {
        use crate::account::{as_player, with};
        use crate::invest::take_profile_dirty;
        let _store = crate::account::test_store();
        // Two players can start from the same imported account.
        for name in ["Alice", "Bob"] {
            as_player(name, || with(|a| {
                a.characters.push(new_character(0));
                a.active = Some(7);
            })).unwrap();
        }
        as_player("Alice", || {
            activity_started(164);
            assert!(take_profile_dirty());
            activity_started(164);
            activity_left();
            assert!(!take_profile_dirty(), "an unfinished activity stays put");
        }).unwrap();
        as_player("Bob", || {
            assert_eq!(current_activity(7), None);
            activity_started(93);
            assert!(take_profile_dirty());
        }).unwrap();
        as_player("Alice", || {
            assert_eq!(current_activity(7), Some((164, false)));
            assert_eq!(current_activity(8), None);
            set_current(164, true);
        }).unwrap();
        as_player("Bob", || {
            activity_left();
            assert_eq!(current_activity(7), Some((93, false)));
            assert!(!take_profile_dirty());
        }).unwrap();
        as_player("Alice", || {
            assert_eq!(current_activity(7), Some((164, true)));
            assert!(take_profile_dirty());
            activity_left();
            assert_eq!(current_activity(7), None);
            assert!(take_profile_dirty());
        }).unwrap();
        assert_eq!(as_player("Bob", || current_activity(7)).unwrap(), Some((93, false)));
    }

    /// The Tower's node in the Director (6796a864, D1_TRACE_DIRECTOR): from the last entry back, the first that holds:
    /// {2:} {4: 3137} {4: 131} {0: 3532} {0: 3554} {0: 3828 and not 3819}. 4 is open, 2 locked, 0 hidden.
    fn towers_state(ch: &crate::account::Character) -> i32 {
        let on = |f: i32| ch.flags.get(&f) == Some(&2);
        if on(3828) && !on(3819) || on(3554) || on(3532) { 0 } else if on(131) || on(3137) { 4 } else { 2 }
    }

    #[test]
    fn an_imported_character_can_go_to_the_tower() {
        let mut ch = new_character(0);
        ch.flags.clear();
        ch.flags.insert(crate::invest::NEW_CHARACTER_FLAG, 1);
        assert!(lacks_unreported(&ch));
        assert_eq!(towers_state(&ch), 2);
        ch.flags.insert(3828, 2); // Cayde's Stash
        assert_eq!(towers_state(&ch), 0);
        finish_unreported(&mut ch);
        assert_eq!(towers_state(&ch), 4);
        assert!(!lacks_unreported(&ch));
        // one that plays the prologue here still has the reveal ahead of it
        let mut ch = new_character(0);
        ch.flags.insert(crate::invest::NEW_CHARACTER_FLAG, 2);
        assert!(!lacks_unreported(&ch));
        ch.flags.insert(crate::bungie::completion_flag(PROLOGUE).unwrap() as i32, 2);
        ch.flags.insert(crate::invest::NEW_CHARACTER_FLAG, 1);
        assert!(!lacks_unreported(&ch));
        assert_eq!(towers_state(&ch), 2);
    }

    #[test]
    fn a_completion_sets_story_progress() {
        let _store = crate::account::test_store();
        let row = |hash: u32| (0..2000).find(|&r| crate::drops::activity_hash(r) == Some(hash)).expect("row");
        let mut a: crate::account::Account = serde_json::from_value(serde_json::json!({"characters": [new_character(0)]})).unwrap();
        a.characters[0].flags.insert(crate::invest::NEW_CHARACTER_FLAG, 2);
        a.active = Some(7);
        crate::account::replace(&crate::account::current(), a).unwrap();
        // the prologue: its completion flag, and the character past the opening story
        let f = complete_activity(row(PROLOGUE)).expect("the prologue's completion flag");
        assert_eq!(Some(f), crate::bungie::completion_flag(PROLOGUE));
        crate::account::with(|a| {
            assert_eq!(a.characters[0].flags.get(&(f as i32)), Some(&2));
            assert_eq!(a.characters[0].flags.get(&crate::invest::NEW_CHARACTER_FLAG), Some(&1));
            assert_eq!(a.flags.get(&crate::invest::PROLOGUE_DONE_FLAG), Some(&2));
        });
        // The Walls Come Down (8055542): its flag, and nothing about the prologue
        crate::account::with(|a| a.flags.clear());
        let g = complete_activity(row(8055542)).expect("a completion flag");
        assert_ne!(f, g);
        crate::account::with(|a| {
            assert_eq!(a.characters[0].flags.get(&(g as i32)), Some(&2));
            assert!(a.flags.is_empty());
        });
    }
}
