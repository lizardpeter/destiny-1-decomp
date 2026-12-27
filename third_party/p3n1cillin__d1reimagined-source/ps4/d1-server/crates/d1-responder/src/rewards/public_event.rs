// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
//! What a public event pays (`grant .. event=TIER[:MATERIAL]`): one of the tiers' own amounts, or, for a character's first gold
//! one since the daily reset, the day's bundle. The amounts are players' figures for the last version (a tester's summary, not
//! checked against a recording; the one recorded silver event paid a Mote of Light, which they do not have). How often a
//! "chance of" comes is not known: [`CHANCE`] and [`EXOTIC_SHARD_CHANCE`] are ours.

use anyhow::{bail, Result};
use d1_loadout::model::Tier as Quality;

use super::currencies::{self, Source, EXOTIC_SHARD, GLIMMER, LEGENDARY_MARKS, MOTE_OF_LIGHT, PLANETARY};
use super::loot::{RewardGrant, LOW_LEVEL_MAX};
use super::store::{Owner, Period, RewardStore};
use super::Rng;

/// Out of 1000 (open values, ours).
pub const CHANCE: u32 = 500;
pub const EXOTIC_SHARD_CHANCE: u32 = 20;
/// The daily counter of a character's gold events.
const GOLD_TODAY: &str = "public_event.gold";

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum Tier {
    Bronze,
    Silver,
    Gold,
}

/// `TIER[:MATERIAL]`: how it ended, and the hash of the planet's material.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct Event {
    pub tier: Tier,
    pub material: Option<u32>,
}

impl Event {
    pub fn parse(word: &str) -> Result<Event> {
        let (tier, material) = word.split_once(':').map_or((word, None), |(t, m)| (t, Some(m)));
        let tier = match tier {
            "bronze" => Tier::Bronze,
            "silver" => Tier::Silver,
            "gold" => Tier::Gold,
            t => bail!("event tier {t:?} is not bronze, silver or gold"),
        };
        let material = material.map(str::parse::<u32>).transpose()?;
        if material.is_some_and(|m| !PLANETARY.contains(&m)) {
            bail!("{word:?} names no planet's material");
        }
        Ok(Event { tier, material })
    }

    pub fn word(&self) -> String {
        let tier = match self.tier {
            Tier::Bronze => "bronze",
            Tier::Silver => "silver",
            Tier::Gold => "gold",
        };
        self.material.map_or(tier.to_string(), |m| format!("{tier}:{m}"))
    }
}

/// Everything one player gets.
#[derive(Debug, Clone, Default, PartialEq, Eq)]
pub struct Payout {
    pub stacks: Vec<(u32, u32)>,
    pub engram: Option<Quality>,
    pub xp: u32,
    pub reputation: u32,
}

/// `first`: the character's first gold one of the day.
pub fn payout(event: Event, first: bool, level: u32, rng: &mut Rng) -> Payout {
    let mut p = Payout::default();
    let mut stack = |item: Option<u32>, n: u32| p.stacks.extend(item.map(|i| (i, n)));
    let mut some = |lo, hi| if rng.chance(CHANCE) { rng.range(lo, hi) } else { 0 };
    match event.tier {
        Tier::Bronze => {
            stack(Some(GLIMMER), 50);
            stack(event.material, some(1, 2));
            p.xp = 500;
        }
        Tier::Silver => {
            stack(Some(GLIMMER), 100);
            stack(event.material, some(2, 3));
            p.xp = 750;
        }
        Tier::Gold if first => {
            stack(Some(LEGENDARY_MARKS), 15);
            stack(event.material, 15);
            stack(Some(MOTE_OF_LIGHT), 5);
            stack(Some(EXOTIC_SHARD), u32::from(rng.chance(EXOTIC_SHARD_CHANCE)));
            (p.xp, p.reputation) = (4000, 25);
        }
        Tier::Gold => {
            stack(Some(GLIMMER), 200);
            stack(event.material, some(2, 5));
            stack(Some(MOTE_OF_LIGHT), some(1, 2));
            (p.xp, p.reputation) = (1500, 25);
        }
    }
    p.stacks.retain(|(_, n)| *n > 0);
    if event.tier == Tier::Gold {
        // "An Uncommon or Rare one"; up to level 15 no Rare one, as everywhere (`loot.drop_chance`).
        let rare = level > LOW_LEVEL_MAX && rng.chance(CHANCE);
        p.engram = Some(if first && level >= 40 { Quality::Legendary } else if rare { Quality::Rare } else { Quality::Uncommon });
    }
    p
}

/// Pay `character`; what the store itself adds, XP and reputation, is returned.
pub fn grant(store: &mut dyn RewardStore, character: u64, event: Event, seed: Option<u64>) -> (RewardGrant, Payout) {
    let me = Owner::Character(character);
    let seed = seed.unwrap_or_else(|| std::hash::BuildHasher::hash_one(&std::collections::hash_map::RandomState::new(), store.now()));
    let mut rng = Rng::new(seed);
    let first = event.tier == Tier::Gold && store.counter(me, GOLD_TODAY, Period::Daily) == 0;
    if event.tier == Tier::Gold {
        store.add_counter(me, GOLD_TODAY, Period::Daily, 1);
    }
    let pays = payout(event, first, store.character_level(character), &mut rng);
    let mut g = RewardGrant { character, seed, rules: vec![if first { "event.first_gold" } else { "event.tier" }], ..Default::default() };
    for &(item, n) in &pays.stacks {
        g.currencies.push(currencies::grant(store, character, item, n, &Source::Activity));
    }
    if let Some(item) = pays.engram.and_then(|q| super::enemy_drops::engram(&mut rng, q)) {
        match super::loot::grant_item(store, character, item, Some(rng.next_u64())) {
            Ok(one) => g.items.extend(one.items),
            Err(e) => tracing::warn!("rewards: a public event's engram {item}: {e}"),
        }
    }
    (g, pays)
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::rewards::store::MemoryStore;

    const ME: u64 = 0xD100_0000_0000_0101;
    const IRON: u32 = PLANETARY[2];

    fn pay(s: &mut MemoryStore, word: &str, seed: u64) -> (RewardGrant, Payout) {
        grant(s, ME, Event::parse(word).unwrap(), Some(seed))
    }

    #[test]
    fn the_word_names_a_tier_and_a_planets_material() {
        for word in ["bronze", "silver:1797491610", "gold:3242866270"] {
            assert_eq!(Event::parse(word).unwrap().word(), word);
        }
        for bad in ["", "platinum", "gold:", "gold:x", "gold:3159615086"] {
            assert!(Event::parse(bad).is_err(), "{bad}");
        }
    }

    #[test]
    fn the_first_gold_of_the_day_is_the_days_bundle_and_the_reset_brings_it_back() {
        let mut s = MemoryStore::with_character(1, ME, 1, 40);
        s.now = 1_798_250_400; // 02:00 UTC, before the reset
        let word = format!("gold:{IRON}");
        pay(&mut s, "silver", 1); // no gold one: the bundle is still open
        let (g, first) = pay(&mut s, &word, 2);
        assert_eq!((first.xp, first.reputation, first.engram, g.items.len()), (4000, 25, Some(Quality::Legendary), 1));
        for (item, n) in [(LEGENDARY_MARKS, 15), (IRON, 15), (MOTE_OF_LIGHT, 5)] {
            assert!(first.stacks.contains(&(item, n)), "{first:?}");
        }
        let (_, second) = pay(&mut s, &word, 3);
        assert_eq!((second.xp, second.reputation), (1500, 25));
        assert!(second.stacks.contains(&(GLIMMER, 200)) && second.engram != Some(Quality::Legendary), "{second:?}");
        s.now += 12 * 3600;
        assert_eq!(pay(&mut s, &word, 4).1.xp, 4000, "after 09:00 UTC");
    }

    #[test]
    fn the_tiers_stay_within_their_amounts() {
        let event = |tier| Event { tier, material: Some(IRON) };
        let of = |p: &Payout, item| p.stacks.iter().find(|s| s.0 == item).map_or(0, |s| s.1);
        let mut seen = std::collections::BTreeSet::new();
        for seed in 0..400 {
            let mut rng = Rng::new(seed);
            let (bronze, silver) = (payout(event(Tier::Bronze), false, 40, &mut rng), payout(event(Tier::Silver), false, 40, &mut rng));
            let gold = payout(event(Tier::Gold), false, 10, &mut rng);
            assert_eq!((bronze.xp, of(&bronze, GLIMMER), silver.xp, of(&silver, GLIMMER)), (500, 50, 750, 100));
            assert_eq!((bronze.reputation, bronze.engram, silver.reputation, silver.engram), (0, None, 0, None));
            assert_eq!((of(&bronze, MOTE_OF_LIGHT), of(&silver, MOTE_OF_LIGHT)), (0, 0));
            assert_eq!(gold.engram, Some(Quality::Uncommon), "level 10");
            seen.insert((0, of(&bronze, IRON)));
            seen.insert((1, of(&silver, IRON)));
            seen.insert((2, of(&gold, IRON)));
            seen.insert((3, of(&gold, MOTE_OF_LIGHT)));
        }
        let of = |k| seen.iter().filter(|s| s.0 == k).map(|s| s.1).collect::<Vec<_>>();
        assert_eq!([of(0), of(1), of(2), of(3)], [vec![0, 1, 2], vec![0, 2, 3], vec![0, 2, 3, 4, 5], vec![0, 1, 2]]);
        let first = payout(event(Tier::Gold), true, 39, &mut Rng::new(1));
        assert_ne!(first.engram, Some(Quality::Legendary), "below level 40");
    }
}
