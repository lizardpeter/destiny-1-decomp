//! The scoreboard row (kind 15, A value `0x808008D0`): each player's counts for the activity, which the rewards
//! screen's table shows once the lifetime is at ended (7).
//!
//! `+0` the players (a count and up to 16 `0x808006E0`), `+0x4A10` the teams, `+0x4CB4` the activity's own counts,
//! `+0x4D18` notices, `+0x4D3C` a category's name, `+0x4D40` the match clock. A player: `+0` its character's key as
//! the player bundle carries it, `+8` a flag, `+0xC` its counts (floats) in the order of the activity's scoreboard
//! definition, `+0x110` its rewards. The missions' definition (`0x80AA3EE6`) has 23 counts; the order is D1
//! Reimagined's (notes/ps4-56578-postgame-2026-10-29.md), as is that the client copies the row to its screens only
//! while the lifetime is below 7, so it goes out before.

use crate::invest::Value;

pub const TYPE: &str = "0x808008d0";

/// Places in the missions' list of counts. The precision kills (18) are not counted: the client's kill incidents
/// name none.
const COUNTS: usize = 23;
const KILLS: usize = 0;
/// The definition counts `player_died` twice.
const DEATHS: [usize; 2] = [20, 22];

/// The hash of no name.
const NONE_HASH: i64 = 0x811C_9DC5;

/// What a player did in the activity.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Score {
    pub kills: u32,
    pub deaths: u32,
}

/// The row for `players`: (character id, score).
pub fn value(players: &[(u64, Score)]) -> Value {
    let int = |v: i64| Some(Value::Int(v));
    let list = |items: Vec<Option<Value>>| Some(Value::Struct(vec![int(items.len() as i64), Some(Value::Array(items))]));
    let players = players
        .iter()
        .take(16)
        .map(|(character, s)| {
            let mut counts = [0.0f32; COUNTS];
            counts[KILLS] = s.kills as f32;
            for d in DEATHS {
                counts[d] = s.deaths as f32;
            }
            let counts = counts.iter().map(|c| Some(Value::Float(*c))).collect();
            Some(Value::Struct(vec![int(character.swap_bytes() as i64), Some(Value::Bool(false)), list(counts), list(Vec::new())]))
        })
        .collect();
    Value::Struct(vec![
        list(players),
        list(Vec::new()),
        list(Vec::new()),
        list(Vec::new()),
        int(NONE_HASH),
        Some(Value::Struct(vec![int(0), int(0)])),
    ])
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::invest::{BitReader, BitWriter};

    #[test]
    fn a_players_counts_survive_the_wire() {
        let v = value(&[(0x2000_0000_070E_7CF3, Score { kills: 41, deaths: 3 })]);
        let mut w = BitWriter::default();
        crate::invest::encode(&mut w, TYPE, &v);
        let Value::Struct(f) = crate::invest::decode(&mut BitReader::new(&w.finish()), TYPE) else { panic!() };
        let Some(Value::Struct(players)) = &f[0] else { panic!() };
        assert_eq!(players[0], Some(Value::Int(1)));
        let Some(Value::Array(rows)) = &players[1] else { panic!() };
        let Some(Value::Struct(p)) = &rows[0] else { panic!() };
        assert_eq!(p[0].as_ref().unwrap().int() as u64, 0x2000_0000_070E_7CF3u64.swap_bytes());
        let Some(Value::Struct(counts)) = &p[2] else { panic!() };
        assert_eq!(counts[0], Some(Value::Int(23)));
        let Some(Value::Array(c)) = &counts[1] else { panic!() };
        assert_eq!((&c[KILLS], &c[18], &c[22]), (&Some(Value::Float(41.0)), &Some(Value::Float(0.0)), &Some(Value::Float(3.0))));
    }
}
