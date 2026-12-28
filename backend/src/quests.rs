//! Quests: what a vendor offers, taken or declined, and the step a character is at.
//!
//! A quest line has an unlock counter that holds the value of the step the character is at (0: never offered) and a flag
//! for one that was declined or abandoned; the item of the step is carried in the Quests section. The lines, their steps and
//! the offers are the client's own data (tools/packages/quests.py -> quests.tsv, quest_offers.tsv). What an answer pays is a
//! reward bundle retail clients do not have; that taking a quest gives the first step's item and puts the counter at that
//! step, and declining does the latter and sets the flag, is read from the conditions around them: the offer is up while
//! the counter is 0, and the Abandoned Quest Kiosk (vendor 34) sells a step's item while the counter is there and the flag is on.
//!
//! Not here: what moves a quest on to its next step, and handing in a finished one (what it pays is not known).

use crate::account::Character;
use std::{collections::HashMap, sync::OnceLock};

/// {i8 vendor, i16 conversation, i16 answer, i32 sale (-1: none)}
pub const ANSWER: u16 = 0x388;

pub struct Line {
    pub counter: i32,
    abandoned: i32,
    /// (counter value, item index)
    pub steps: Vec<(i32, usize)>,
}

fn table(text: &'static str) -> impl Iterator<Item = Vec<&'static str>> {
    text.lines().filter(|l| !l.starts_with('#')).skip(1).map(|l| l.split('\t').collect())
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
                (c[0].parse().expect("an item"), Line { counter: c[1].parse().expect("a counter"), abandoned: c[2].parse().expect("a flag"), steps: steps.collect() })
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

/// Answer an offer: the item it gives, if it does. Refused for a quest the character has had an answer for.
pub fn answer(ch: &mut Character, vendor: i64, conversation: i64, reply: i64) -> Result<Option<usize>, String> {
    let (line, answers) = offered(vendor, conversation).ok_or_else(|| format!("conversation {conversation} of vendor {vendor} offers no quest the backend knows"))?;
    if !(0..answers).contains(&reply) {
        return Err(format!("no answer {reply}"));
    }
    if ch.counters.get(&line.counter).is_some_and(|v| *v != 0) {
        return Err("that quest has its answer".to_string());
    }
    let (value, item) = line.steps[0];
    ch.counters.insert(line.counter, value);
    ch.flags.insert(line.abandoned, if reply == 0 { 1 } else { 2 });
    Ok((reply == 0).then_some(item))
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
