//! Player objectives (kind 32): the value that shows one, with its waypoint and its progress counter
//! (docs/mission-scripts.md, "Waypoints and the progress counter").
//!
//! The client copies the whole A value (`0x80802A1B`, 0x2F0 bytes) to its objective at `+0x1B0` (`0040a8d0`). Read there:
//! - `+0x00` mode: the HUD shows 1 (NEW MISSION) and 3 (`0040ad60`, `0040ae20`).
//! - `+0x00` 4: done, with the notice of it, which the HUD keeps for 5 s (`00991cb9`, `00991e85`, `00a714e8`; D1 Reimagined's reading).
//! - `+0x0c` which of the definition's texts it shows (`0040ae20`), and `+0x2C4` the number the HUD's entry takes from it (`0040b01c`): the
//!   kind of a patrol mission, as on its beacon (that it is the same number is an inference).
//! - `+0x04` a trigger volume row that says whether the player is where the marker leads; none: the bubble below says it
//!   (`003d87b0`).
//! - `+0x30`, `+0x34` the counter and its total; `+0x38` a row to count from instead (a squad's living, an object's
//!   health), so it must be none for the two numbers to count (`0040ae20`). Whether and how a counter shows is in the
//!   objective's definition (`+0x12` of its text entry).
//! - `+0x40` ten waypoints of 0x40 bytes (`0x8080293C`): `+0x00` type (0 none), `+0x0c` the target's bubble, `+0x10` a
//!   position, `+0x20` the target row. A waypoint with a type and a target is entered in the HUD's list of eight, any
//!   other is taken out (`003d77a0`). The client finds the target itself (`0010a010`, `00109880`): a nav point where its
//!   definition puts it, a squad's living members, an object, a player; the position is for a target it cannot find.
//! - `+0x2C0` a player mask that only objectives of other types than these ask.
//!
//! The bubble is an index, not a machine: the marker compares it with the player's bubble and the path to the target
//! starts from the registry slot of its slice set, `(bubble & 0x3f) * 8`, without a check (`0010d950`, `0012d6c0`,
//! `00345860`).

use std::collections::HashMap;
use std::sync::OnceLock;

use crate::invest::{self, Value};
use crate::sensor::{RowKey, NONE_HASH};

pub const TYPE: &str = "0x80802a1b";
pub const NAV_POINT: u8 = 44;
/// The bubble of a target whose bubble is not known: at 0x80 and up no slice set is read (`0010d950`).
const NO_BUBBLE: i32 = -1;

/// Where the packages put a nav point row (tools/packages/nav_points.py): its bubble (-1 none) and its place.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct NavPoint {
    pub bubble: i32,
    pub position: [f32; 3],
}

/// A nav point row's place; None when the packages have no such row.
pub fn nav_point(k: RowKey) -> Option<NavPoint> {
    static T: OnceLock<HashMap<(u32, u16), NavPoint>> = OnceLock::new();
    let t = T.get_or_init(|| {
        let rows = include_str!("../../analysis/ps4-0133/worlds/nav_points.tsv").lines().filter(|l| l.starts_with("0x"));
        rows.map(|l| {
            let f: Vec<&str> = l.split('\t').collect();
            let group = u32::from_str_radix(&f[0][2..], 16).expect("group");
            let at = |i: usize| f[i].parse().expect("a coordinate");
            let p = NavPoint { bubble: f[2].parse().expect("bubble"), position: [at(3), at(4), at(5)] };
            ((group, f[1].parse().expect("index")), p)
        })
        .collect()
    });
    t.get(&(k.group, k.index)).copied().filter(|_| k.kind == NAV_POINT)
}

/// What a waypoint points at: a row, and the nav point that says its bubble and stands in for it.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Waypoint {
    pub target: RowKey,
    pub nav: Option<RowKey>,
}

/// A counter: how much of how many.
#[derive(Debug, Clone, Copy, PartialEq)]
pub struct Progress {
    pub current: i32,
    pub total: i32,
}

/// What the scripts have made of an objective.
#[derive(Debug, Clone, Copy, Default, PartialEq)]
pub struct Objective {
    /// 0 cleared, 1 incoming, 2 active, 3 complete, 4 complete and shown as such until it is cleared
    pub stage: u8,
    /// which of its definition's texts
    pub directive: i32,
    /// a patrol mission's kind, 0 none
    pub patrol: i32,
    pub waypoint: Option<Waypoint>,
    pub progress: Option<Progress>,
}

impl Objective {
    /// Whether the client shows it: in the other stages it is sent cleared, whatever else it holds.
    pub fn shown(&self) -> bool {
        matches!(self.stage, 1 | 2 | 4)
    }

    /// Its A value (`TYPE`). Mode 1 shows the NEW MISSION banner with the title, 3 the title alone (D1 Reimagined's
    /// reading, seen in the game); a cleared objective is zero with no player mask.
    pub fn value(&self) -> Value {
        let mut b = vec![0u8; 0x2F0];
        b[0x2C0..0x2C4].fill(0xFF);
        if !self.shown() {
            return invest::from_image(TYPE, &b);
        }
        b[0] = match self.stage {
            1 => 1,
            4 => 4,
            _ => 3,
        };
        b[0x0C..0x10].copy_from_slice(&self.directive.to_le_bytes());
        b[0x2C4..0x2C8].copy_from_slice(&self.patrol.to_le_bytes());
        put_ref(&mut b, 0x04, None);
        // Without a count `+0x38` stays a row there is none of (0/0/0), which hides the counter: objectives whose
        // definition shows one but whose script does not count would read 0/0.
        if let Some(p) = self.progress {
            b[0x30..0x34].copy_from_slice(&p.current.to_le_bytes());
            b[0x34..0x38].copy_from_slice(&p.total.to_le_bytes());
            put_ref(&mut b, 0x38, None);
        }
        if let Some(w) = self.waypoint {
            let nav = w.nav.and_then(nav_point);
            b[0x40] = 1;
            put_ref(&mut b, 0x44, None);
            b[0x4C..0x50].copy_from_slice(&nav.map_or(NO_BUBBLE, |n| n.bubble).to_le_bytes());
            for (i, v) in nav.map_or([0.0; 3], |n| n.position).iter().enumerate() {
                b[0x50 + 4 * i..0x54 + 4 * i].copy_from_slice(&v.to_le_bytes());
            }
            put_ref(&mut b, 0x60, Some(w.target));
        }
        invest::from_image(TYPE, &b)
    }
}

fn put_ref(b: &mut [u8], at: usize, k: Option<RowKey>) {
    let (group, kind, index) = k.map_or((NONE_HASH as u32, 0xFF, 0xFFFF), |k| (k.group, k.kind, k.index));
    b[at..at + 4].copy_from_slice(&group.to_le_bytes());
    b[at + 4] = kind;
    b[at + 6..at + 8].copy_from_slice(&index.to_le_bytes());
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::invest::{BitReader, BitWriter};

    #[test]
    fn a_patrol_missions_kind_text_and_end_are_sent() {
        let f = sent(Objective { stage: 4, directive: 7, patrol: 8, ..Default::default() });
        let int = |i: usize| f[i].as_ref().unwrap().int();
        assert_eq!((int(0), int(2), int(10)), (4, 7, 8));
    }

    const HIGHWAY: u32 = 0x992B_B471;

    /// The value's fields as the client decodes them from the wire.
    fn sent(o: Objective) -> Vec<Option<Value>> {
        let mut w = BitWriter::default();
        invest::encode(&mut w, TYPE, &o.value());
        let data = w.finish();
        let Value::Struct(f) = invest::decode(&mut BitReader::new(&data), TYPE) else { panic!() };
        f
    }

    fn part(f: &Option<Value>) -> &[Option<Value>] {
        match f {
            Some(Value::Struct(v)) | Some(Value::Array(v)) => v,
            o => panic!("{o:?}"),
        }
    }

    fn int(f: &Option<Value>) -> i64 {
        f.as_ref().expect("a value").int()
    }

    /// {group, kind, index}
    fn row(f: &Option<Value>) -> (i64, i64, i64) {
        let r = part(f);
        (int(&r[0]) & 0xFFFF_FFFF, int(&r[1]), int(&r[2]))
    }

    const NONE: (i64, i64, i64) = (NONE_HASH, -1, -1);

    #[test]
    fn a_stage_is_a_mode_and_a_cleared_objective_has_nothing_else() {
        let nav = RowKey { group: HIGHWAY, kind: NAV_POINT, index: 87 };
        for (stage, mode) in [(1u8, 1i64), (2, 3), (0, 0), (3, 0)] {
            let o = Objective { stage, waypoint: Some(Waypoint { target: nav, nav: Some(nav) }), progress: Some(Progress { current: 1, total: 3 }), ..Default::default() };
            let f = sent(o);
            assert_eq!(int(&f[0]), mode, "stage {stage}");
            assert_eq!(int(&part(&part(&f[8])[0])[0]), i64::from(mode != 0), "a waypoint in stage {stage}");
            assert_eq!(int(&f[6]), if mode != 0 { 3 } else { 0 }, "a total in stage {stage}");
            assert_eq!(int(&f[9]), -1, "+0x2C0");
        }
    }

    #[test]
    fn a_waypoint_names_its_nav_point_and_the_bubble_it_is_in() {
        // "Enter the Wall", A Guardian Rises' first objective: nav point 87 in bubble 14, by the cars
        let nav = RowKey { group: HIGHWAY, kind: NAV_POINT, index: 87 };
        let f = sent(Objective { stage: 2, waypoint: Some(Waypoint { target: nav, nav: Some(nav) }), progress: None, ..Default::default() });
        // nothing says whether the player is there but the bubble
        assert_eq!(row(&f[1]), NONE);
        let points = part(&f[8]);
        let p = part(&points[0]);
        assert_eq!((int(&p[0]), int(&p[3])), (1, 14));
        assert_eq!(row(&p[5]), (i64::from(HIGHWAY), 44, 87));
        let at: Vec<f32> = part(&p[4]).iter().map(|v| if let Some(Value::Float(x)) = v { *x } else { panic!("{v:?}") }).collect();
        assert_eq!(at[..3], [375.725, -796.574, 13.351]);
        assert!(points[1..].iter().all(|p| int(&part(p)[0]) == 0), "one waypoint");
        // the graveyard's is in another bubble
        assert_eq!(nav_point(RowKey { index: 88, ..nav }).unwrap().bubble, 12);
        // without one there is no waypoint at all
        let f = sent(Objective { stage: 2, ..Default::default() });
        assert_eq!(int(&part(&part(&f[8])[0])[0]), 0);
    }

    #[test]
    fn a_waypoint_on_another_row_keeps_its_nav_point_as_the_place() {
        let nav = RowKey { group: HIGHWAY, kind: NAV_POINT, index: 87 };
        let squad = RowKey { group: HIGHWAY, kind: crate::sensor::kind::SQUAD, index: 5 };
        let f = sent(Objective { stage: 2, waypoint: Some(Waypoint { target: squad, nav: Some(nav) }), progress: None, ..Default::default() });
        let p = part(&part(&f[8])[0]);
        assert_eq!(row(&p[5]), (i64::from(HIGHWAY), 1, 5));
        assert_eq!(int(&p[3]), 14);
        // a target of no known bubble must not name one: the client would read that bubble's slice set
        let f = sent(Objective { stage: 2, waypoint: Some(Waypoint { target: squad, nav: None }), progress: None, ..Default::default() });
        assert_eq!(int(&part(&part(&f[8])[0])[3]), -1);
    }

    #[test]
    fn a_counter_is_counted_from_its_own_numbers() {
        let f = sent(Objective { stage: 2, waypoint: None, progress: Some(Progress { current: 1, total: 3 }), ..Default::default() });
        assert_eq!((int(&f[5]), int(&f[6])), (1, 3));
        assert_eq!(row(&f[7]), NONE, "no row to count from");
        // a script that does not count shows no counter
        assert_ne!(row(&sent(Objective { stage: 2, ..Default::default() })[7]), NONE);
    }
}
