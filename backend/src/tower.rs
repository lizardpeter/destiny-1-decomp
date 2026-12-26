//! The Tower's people. Its vendors and civilians are squads, as enemies are, and no script of the Tower's is known (D1
//! Reimagined has none for it either), so the host places them itself, once, when the client loads the part of the Tower
//! they are in: every squad its bundles declare, but these.
use crate::sensor::{kind, RowKey};

/// Xur is there from Friday's reset to Sunday's, 09:00 UTC (D1 Reimagined's reading of the manifest's schedules), in one of
/// the three places that have a black market vendor. Which one in which week was Bungie's to say: here they take turns.
const XUR: [(u32, u16); 3] = [(0x8cc3_1436, 41), (0x8d3f_1166, 38), (0x19d4_3443, 38)];
/// `sq_boulevard_vendor_playtest`: by its name for Bungie's tests.
const PLAYTEST: (u32, u16) = (0x8d3f_1166, 41);

pub fn is_tower(scenario: &str) -> bool {
    scenario.starts_with("city_tower_")
}

/// Whether a squad of the Tower's is there at `time` (seconds since 1970).
pub fn is_there(squad: RowKey, time: i64) -> bool {
    let k = (squad.group, squad.index);
    if let Some(place) = XUR.iter().position(|x| *x == k) {
        const DAY: i64 = 86400;
        // (1 January 1970 was a Thursday: a week from the Friday after, 09:00)
        let since = time - DAY - 9 * 3600;
        return since.rem_euclid(7 * DAY) < 2 * DAY && since.div_euclid(7 * DAY).rem_euclid(XUR.len() as i64) == place as i64;
    }
    k != PLAYTEST
}

/// Who walks about, and the objective (row, its first task) that has the way they go. The others stay where they are made.
pub fn round(squad: RowKey) -> Option<RowKey> {
    let index = match (squad.group, squad.index) {
        (0x8cc3_1436, 24) => 1, // sq_underwatch_walkers1: obj_underwatch_patrol_walkers1
        (0x8cc3_1436, 25) => 2, // and their 2
        (0x8d3f_1166, 34) => 0,      // sq_boulevard_civ_walkers1: obj_patrol_lower
        (0x8d3f_1166, 36) => 1,      // sq_boulevard_civ_walkers2: obj_patrol_upper
        _ => return None,
    };
    Some(RowKey { group: squad.group, kind: kind::OBJECTIVE, index })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn xur_comes_for_two_days_a_week_to_one_place() {
        let at = |t: i64| XUR.iter().filter(|(group, index)| is_there(RowKey { group: *group, kind: kind::SQUAD, index: *index }, t)).count();
        let friday = 1_798_189_200; // 2026-12-25 09:00 UTC
        assert_eq!([at(friday - 1), at(friday), at(friday + 2 * 86400 - 1), at(friday + 2 * 86400)], [0, 1, 1, 0]);
        let place = |t: i64| XUR.iter().position(|(group, index)| is_there(RowKey { group: *group, kind: kind::SQUAD, index: *index }, t));
        assert_ne!(place(friday), place(friday + 7 * 86400));
    }

    #[test]
    fn the_towers_squads_are_in_the_packages() {
        for (group, index) in XUR.into_iter().chain([PLAYTEST]) {
            assert_eq!(crate::squads::cells(RowKey { group, kind: kind::SQUAD, index }).is_some(), true);
        }
        for (group, index) in [(0x8cc3_1436, 24), (0x8cc3_1436, 25), (0x8d3f_1166, 34), (0x8d3f_1166, 36)] {
            let way = round(RowKey { group, kind: kind::SQUAD, index }).unwrap();
            assert!(crate::squads::task_at(way, 0).is_some());
        }
    }
}
