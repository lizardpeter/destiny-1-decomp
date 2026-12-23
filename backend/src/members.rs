//! Named squad members placed by their own rows (kind 2, A `0x80800868`, B `0x808005D9`): what the host says of one, the
//! orders it is given, the squads it brings, and what the client's sense of it means (docs/mission-scripts.md,
//! "Named members and carriers").
//!
//! The client's component of the row keeps its B value at `+0x1AC` and the row's unit at `+0x218`. Each A value goes
//! through `001be780`:
//! - a new generation (`+0`) first puts the unit it has away by `+4` (`001bea00`: 0 deletes it, 1 kills it, anything
//!   else keeps it) and starts B over, so the script's cookie and the drop's number count from 0 again;
//! - with `+6` set, not dead and no unit, it makes one (`001beb40`, `001be140`), unless `+5` is 1, 3 or 4. 3 leaves it to a
//!   carrier's drop (`001bedf0`);
//! - a new cookie (`+0xB0`) starts the command script behind it at order `+0xB4` (`001be5c0`, `001683d0`);
//! - a new drop number (`+0x904`) hands the squads behind `+0x8C0` to the unit's own dropper (`001bde70`).
//!
//! The unit's death or its deletion by the game sets B `+0x44` (`001bec40`), and it is not made again before a new
//! generation. It is never counted among its squad's dead or living: both skip a member that has a row (`0017abb0`,
//! `00103f70`), so its squad must ask for nobody in its cell or a second body appears there.
use crate::invest::{self, Value};
use crate::sensor::{kind, none_ref, RowKey, MEMBER_TYPE, NONE_HASH};

/// The most orders of one command script (`0x80804242`), and the most squads of one drop (`0x80804288`).
pub const MAX_ORDERS: usize = 32;
pub const MAX_DROPS: usize = 8;

/// How a squad (`+0x75`) or a named member (`+5`) comes into the world: as placed; let go by its carrier; a carrier has it
/// and the client makes no body of it by itself (`00102c10`, `001beb40`).
pub const PLACED: u8 = 0;
pub const LET_GO: u8 = 2;
pub const CARRIED: u8 = 3;

/// One order of a command script. The numbers and payloads are those of the client's factory `001684a0`; every one ends by
/// its own rule (end condition 0, `00168ba0`).
#[derive(Clone, Debug, PartialEq)]
pub enum Order {
    /// 0: put at a point of a path (`00169a60`)
    SnapTo(RowKey, i32),
    /// 1: play a scripted sequence, by its name
    Sequence(u32),
    /// 2: wait so many seconds (`00169080`)
    Sleep(f32),
    /// 3: go to a point of a path; the last says to stop there. Without it the way goes on to the next `MoveTo`
    /// that has it (`001688f0`)
    MoveTo(RowKey, i32, bool),
    /// 7: set a channel of the body, four numbers (`00169f80`, `00311450`)
    Channel(u32, [f32; 4]),
    /// 8: face a point
    Face(RowKey, i32),
    /// 9: use an ability: its name, its argument and the point it is aimed at (`0016a100`)
    Ability(u32, u32, Option<(RowKey, i32)>),
}

fn put(b: &mut [u8], at: usize, v: u32) {
    b[at..at + 4].copy_from_slice(&v.to_le_bytes());
}

fn put_ref(b: &mut [u8], at: usize, k: RowKey) {
    put(b, at, k.group);
    b[at + 4] = k.kind;
    b[at + 5] = 0;
    b[at + 6..at + 8].copy_from_slice(&k.index.to_le_bytes());
}

impl Order {
    /// Its 64-byte image: `+0` the order, `+4` the end condition, `+0x10` the payload.
    fn image(&self, b: &mut [u8]) {
        let point = |b: &mut [u8], k: &RowKey, i: i32| {
            put_ref(b, 0x10, *k);
            put(b, 0x18, i as u32);
        };
        match self {
            Order::SnapTo(k, i) => {
                b[0] = 0;
                point(b, k, *i);
            }
            Order::Sequence(name) => {
                b[0] = 1;
                put(b, 0x10, *name);
            }
            Order::Sleep(s) => {
                b[0] = 2;
                put(b, 0x10, s.to_bits());
            }
            Order::MoveTo(k, i, stop) => {
                b[0] = 3;
                point(b, k, *i);
                b[0x1C] = *stop as u8;
            }
            Order::Channel(name, v) => {
                b[0] = 7;
                put(b, 0x10, *name);
                for (i, f) in v.iter().enumerate() {
                    put(b, 0x14 + 4 * i, f.to_bits());
                }
            }
            Order::Face(k, i) => {
                b[0] = 8;
                point(b, k, *i);
            }
            // the word at +8 of the payload was not seen read; it keeps the 0 the client's reader starts from (`001c0950`).
            // The slot (+0x14) is -1 (none, what the other orders answer: `00168f30`).
            Order::Ability(name, argument, at) => {
                b[0] = 9;
                put(b, 0x10, *name);
                put(b, 0x14, *argument);
                none_ref(b, 0x1C);
                b[0x24] = 0xFF;
                b[0x25] = 0xFF;
                if let Some((k, i)) = at {
                    put_ref(b, 0x1C, *k);
                    b[0x25] = *i as u8;
                }
            }
        }
    }
}

/// A named member as the mission's scripts have it.
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Member {
    /// 0 never placed
    pub generation: u32,
    /// it is to be there
    pub up: bool,
    /// `+4`: what a new generation does with the body it finds
    dispose: i8,
    /// `+5`
    pub mode: u8,
    cookie: u32,
    orders: Vec<Order>,
    /// the squads it is letting go, and the number of that drop
    pub drops: Vec<RowKey>,
    pub drop_id: u32,
}

impl Member {
    /// A new body, or the same one where it still stands (`+4` -1).
    pub fn place(&mut self) {
        self.next(-1, true);
    }

    /// Gone without a death, or killed.
    pub fn put_away(&mut self, kill: bool) {
        self.next(kill as i8, false);
    }

    fn next(&mut self, dispose: i8, up: bool) {
        *self = Member { generation: self.generation + 1, up, dispose, cookie: self.cookie, ..Member::default() };
    }

    pub fn execute(&mut self, orders: Vec<Order>) {
        self.cookie += 1;
        self.orders = orders;
        self.orders.truncate(MAX_ORDERS);
    }

    /// The order script it was given last: its cookie and length.
    pub fn script(&self) -> (i64, i64) {
        (self.cookie as i64, self.orders.len() as i64)
    }

    /// Let this squad go too. A new number replaces a drop still going on, so the list names those not yet let go.
    pub fn drop_squad(&mut self, squad: RowKey) {
        if !self.drops.contains(&squad) {
            self.drops.push(squad);
        }
        self.drop_id += 1;
    }

    /// The row's A value (2312 bytes). `+8`: four names with a counter, unused: the empty name; `+0x2C` its behaviour,
    /// unchanged at number 0; `+0x50` no path to be placed at (read by `001bcd60` only) and `+0x58` no point.
    pub fn value(&self) -> Value {
        let mut b = vec![0u8; 0x908];
        put(&mut b, 0, self.generation);
        b[4] = self.dispose as u8;
        b[5] = self.mode;
        b[6] = self.up as u8;
        for at in [0x08, 0x10, 0x18, 0x20] {
            put(&mut b, at, NONE_HASH as u32);
        }
        none_ref(&mut b, 0x50);
        put(&mut b, 0x58, u32::MAX);
        if !self.orders.is_empty() {
            put(&mut b, 0xB0, self.cookie);
            put(&mut b, 0xB8, self.orders.len() as u32);
            for (i, o) in self.orders.iter().enumerate() {
                o.image(&mut b[0xC0 + 0x40 * i..0x100 + 0x40 * i]);
            }
        }
        // (the number stays when the last of them is let go: another one would be a new drop)
        let drops = &self.drops[..self.drops.len().min(MAX_DROPS)];
        put(&mut b, 0x8C0, drops.len() as u32);
        for (i, k) in drops.iter().enumerate() {
            put_ref(&mut b, 0x8C4 + 8 * i, *k);
        }
        put(&mut b, 0x904, self.drop_id);
        invest::from_image(MEMBER_TYPE, &b)
    }
}

/// What the client's senses say of a member (B `0x808005D9`), put together: a sense that leaves a number out does not
/// change it.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Sense {
    pub generation: i64,
    /// `+0xC`, `+0x10`: the order it is at (their number when all are done, `00168a60`) and whose script that is
    pub order: i64,
    pub cookie: i64,
    /// `+0x30`, `+0x34`: the drop it took last, and whether it is still at it (`001bf660` ends it)
    pub drop_id: i64,
    pub dropping: bool,
    /// `+0x3C`: how much of its health it has (`001bf2a0`). 4 bits: 0 none, 15 all
    pub health: i64,
    /// `+0x44`: it died, or could not be made
    pub dead: bool,
}

impl Sense {
    pub fn sense(&mut self, image: &Value) {
        let Value::Struct(f) = image else { return };
        let int = |f: &[Option<Value>], i: usize| f.get(i).cloned().flatten().map(|v| v.int());
        if let Some(g) = int(f, 0).filter(|g| *g != self.generation) {
            *self = Sense { generation: g, health: 15, ..Sense::default() };
        }
        if let Some(Some(Value::Struct(s))) = f.get(3) {
            self.order = int(s, 0).unwrap_or(self.order);
            self.cookie = int(s, 1).unwrap_or(self.cookie);
        }
        self.drop_id = int(f, 5).unwrap_or(self.drop_id);
        self.dropping = int(f, 6).map_or(self.dropping, |v| v != 0);
        self.health = int(f, 8).unwrap_or(self.health);
        self.dead = int(f, 10).map_or(self.dead, |v| v != 0);
    }

    /// Whether `m`'s body stands; None while the client does not run its present generation.
    pub fn alive(&self, m: &Member) -> Option<bool> {
        if !m.up {
            return Some(false);
        }
        (m.generation > 0 && self.generation == m.generation as i64).then_some(!self.dead)
    }

    /// Its health from 0 to 1. The two ends are exact, the numbers between stand for the middle of their step (`00091850`
    /// with its last flag set; without it each would be the middle of a sixteenth, less than 0.04 away).
    pub fn health(&self) -> f64 {
        match self.health {
            _ if self.dead => 0.0,
            n if n <= 0 => 0.0,
            n if n >= 15 => 1.0,
            n => (n as f64 - 0.5) / 14.0,
        }
    }

    /// Whether `m`'s last drop is over.
    pub fn drop_done(&self, m: &Member) -> bool {
        self.generation == m.generation as i64 && (self.dead || self.drop_id == m.drop_id as i64 && !self.dropping)
    }
}

/// Whether a row can be a point's: the client looks a path up by these two kinds only (`0010a690`).
pub fn is_path(k: RowKey) -> bool {
    matches!(k.kind, kind::POINTS | kind::PLACED_POINTS)
}

#[cfg(test)]
pub mod tests {
    use super::*;

    const PATH: RowKey = RowKey { group: 0x2495_F541, kind: 56, index: 177 };
    fn squad(index: u16) -> RowKey {
        RowKey { group: 0x2495_F541, kind: kind::SQUAD, index }
    }

    /// A member's sense as the client would send it.
    pub fn sense(generation: i64, script: (i64, i64), drop: (i64, bool), health: i64, dead: bool) -> Value {
        let int = |v: i64| Some(Value::Int(v));
        let mut f: Vec<Option<Value>> = vec![None; 12];
        f[0] = int(generation);
        f[3] = Some(Value::Struct(vec![int(script.1), int(script.0), None, Some(Value::Bool(false))]));
        f[5] = int(drop.0);
        f[6] = int(drop.1 as i64);
        f[8] = int(health);
        f[10] = Some(Value::Bool(dead));
        f[11] = Some(Value::Bool(true));
        Value::Struct(f)
    }

    /// As it goes out and comes back.
    fn sent(m: &Member) -> Vec<Option<Value>> {
        let mut w = invest::BitWriter::default();
        invest::encode(&mut w, MEMBER_TYPE, &m.value());
        let bits = w.bit_len();
        let bytes = w.finish();
        let mut r = invest::BitReader::new(&bytes);
        let Value::Struct(f) = invest::decode(&mut r, MEMBER_TYPE) else { panic!() };
        assert!(!r.overrun && r.remaining_bits() < 8 && bits > 0, "{} bits left", r.remaining_bits());
        f
    }

    fn at(v: &Option<Value>, path: &[usize]) -> Option<Value> {
        path.iter().fold(v.clone(), |v, i| match v {
            Some(Value::Struct(f) | Value::Array(f)) => f.get(*i).cloned().flatten(),
            _ => None,
        })
    }

    #[test]
    fn the_orders_of_a_dropship_go_out() {
        let mut m = Member::default();
        m.place();
        m.execute(vec![
            Order::SnapTo(PATH, 0),
            Order::Ability(7, 8, None),
            Order::MoveTo(PATH, 1, true),
            Order::Channel(9, [1.0; 4]),
            Order::Sleep(2.5),
            Order::Ability(7, 8, Some((PATH, 3))),
        ]);
        let f = sent(&m);
        let int = |p: &[usize]| at(&f[6], p).unwrap_or_else(|| panic!("{p:?}")).int();
        assert_eq!((at(&f[0], &[]).unwrap().int(), at(&f[1], &[]).unwrap().int(), at(&f[3], &[])), (1, -1, Some(Value::Bool(true))));
        assert_eq!((int(&[0]), int(&[1]), int(&[2, 0])), (1, 0, 6), "cookie, first order, how many");
        // each: the order, its end condition, the payload
        let order = |i: usize, p: &[usize]| int(&[&[2, 1, i][..], p].concat());
        assert_eq!((0..6).map(|i| order(i, &[0])).collect::<Vec<_>>(), [0, 9, 3, 7, 2, 9]);
        assert!((0..6).all(|i| order(i, &[1]) == 0));
        assert_eq!([0, 1, 2].map(|i| order(0, &[2, 0, i]) as u32), [0x2495_F541, 56, 177]);
        assert_eq!((order(2, &[2, 1]), order(2, &[2, 2])), (1, 1), "to point 1, and stop");
        assert_eq!((order(1, &[2, 0]), order(1, &[2, 1]), order(1, &[2, 4]), order(1, &[2, 5])), (7, 8, -1, -1), "no target");
        assert_eq!((order(5, &[2, 3, 2]), order(5, &[2, 5])), (177, 3), "aimed at the path's point 3");
        assert_eq!(at(&f[6], &[2, 1, 3, 2, 1, 3]), Some(Value::Float(1.0)));
        assert_eq!(at(&f[6], &[2, 1, 4, 2, 0]), Some(Value::Float(2.5)));
    }

    #[test]
    fn a_new_drop_has_a_new_number_and_a_new_body_none() {
        let mut m = Member::default();
        m.place();
        m.drop_squad(squad(22));
        m.drop_squad(squad(23));
        let f = sent(&m);
        assert_eq!((at(&f[7], &[0, 0]).unwrap().int(), at(&f[7], &[1]).unwrap().int()), (2, 2));
        assert_eq!([0, 1].map(|i| at(&f[7], &[0, 1, i, 2]).unwrap().int()), [22, 23]);
        m.place();
        let f = sent(&m);
        assert_eq!((at(&f[7], &[0, 0]).unwrap().int(), at(&f[7], &[1]).unwrap().int()), (0, 0), "the client counts from 0 again");
        assert_eq!(at(&f[6], &[0]).unwrap().int(), 0, "and holds no script");
        m.put_away(true);
        let f = sent(&m);
        assert_eq!((at(&f[0], &[]).unwrap().int(), at(&f[1], &[]).unwrap().int(), at(&f[3], &[])), (3, 1, Some(Value::Bool(false))));
    }

    #[test]
    fn a_member_is_known_by_its_own_sense() {
        let mut m = Member::default();
        let mut s = Sense::default();
        assert_eq!(s.alive(&m), Some(false), "never placed");
        m.place();
        assert_eq!(s.alive(&m), None, "not sensed yet");
        m.drop_squad(squad(22));
        s.sense(&sense(1, (0, 0), (1, true), 15, false));
        assert_eq!((s.alive(&m), s.drop_done(&m), s.health()), (Some(true), false, 1.0));
        // what a sense leaves out stands
        let mut part = vec![None; 12];
        part[6] = Some(Value::Int(0));
        part[8] = Some(Value::Int(1));
        s.sense(&Value::Struct(part));
        assert_eq!((s.alive(&m), s.drop_done(&m)), (Some(true), true));
        assert!(s.health() > 0.0 && s.health() < 0.05);
        m.drop_squad(squad(23));
        assert!(!s.drop_done(&m), "the next drop is not that one");
        s.sense(&sense(1, (0, 0), (1, false), 15, true));
        assert_eq!((s.alive(&m), s.drop_done(&m), s.health()), (Some(false), true, 0.0), "a dead carrier drops nobody any more");
        m.place();
        assert_eq!(s.alive(&m), None);
        s.sense(&sense(2, (0, 0), (0, false), 15, false));
        assert_eq!(s.alive(&m), Some(true));
    }
}
