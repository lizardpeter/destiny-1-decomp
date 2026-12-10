//! Sensor rows: how the activity host drives a mission (docs/activity-host-sensors.md).
//!
//! The host keeps one row per sensor the client's world declares and sends their auth images in
//! host message 5 `sensor_auth_update`. The client sends sense back in message 6
//! `sensor_sense_update`. Nothing here replicates entities: the client spawns to match the rows.
//!
//! ## Message 5 (client decoder 0x2A1C40, walker 0x2D0CD0; MSB-first bitstream)
//! ```text
//! u8   gen            must equal the world's +0x1D, else the frame is ignored
//! 1    authority      if set: 65 bits + an authority object (not sent here)
//! u32  stamp          stored by 0x2A2910, no ordering check
//! 1    init           1 sets the walker's latch (+0x62C); 0-frames are ignored until it is set
//! per entry:
//!   1    present      0 ends the frame
//!   55   name         client reference 0x808004B1 {u32 group, i8 kind, i16 index}
//!   u32  length       bits that follow, to the end of the entry (the client skips with it)
//!   if the row has an A tag:
//!     1    fresh      reset to the type's default before decoding (needed while pending)
//!     ...  A image    1 present bit + the type's descriptor serialization (0x2C9AE0 -> 0x101EB30)
//!   if the row has a B tag:
//!     1    has_b
//!     if has_b: 1 flag (row +0x16), 1 fresh, B image, u32 revision (row +0x10)
//! ```
//! A row's pending byte (+0x15) is cleared only by a fresh entry, so the first frame of a world
//! names every row; completion waits for none pending.
//!
//! ## Message 6 (client writer 0x2D0640)
//! `1 initial (first sense of this world), u8 gen, 1 reserved, entries (1 present, name, B image
//! against the last one sent, u32 revision)`. Only the header and the first present bit are read
//! here: a sense frame is the client saying its world is set up, a later frame with entries is
//! the client reporting a change. The B images are delta-encoded (0x2C9D20) and not decoded yet.

use crate::invest::{self, BitReader, BitWriter, Value};
use std::collections::BTreeMap;
use std::time::{Duration, Instant};
use tracing::info;

pub const HOST_SENSOR_AUTH_UPDATE: u32 = 5;
pub const CLIENT_SENSOR_SENSE_UPDATE: u32 = 6;

const TYPE_NAME: &str = "0x808004b1";

/// The host's tick: stamps count 10 Hz ticks from the first frame of a table.
pub const TICK: Duration = Duration::from_millis(100);
/// Idle frames after this long without another one.
const HEARTBEAT_AFTER: Duration = Duration::from_secs(3);
/// The full list is sent again at this interval until the client's first sense shows it is in
/// the world (frames sent before the world is set up are dropped by 0x2A1C40).
const FULL_LIST_RETRY: Duration = Duration::from_secs(1);

/// A sensor row's name: the client reference {group key, kind, index}.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord, Hash)]
pub struct RowKey {
    pub group: u32,
    pub kind: u8,
    pub index: u16,
}

/// Row kinds (the client reference's i8) whose A image type is known and written here.
/// Others are declared by the world but held back until their layout is established: a wrong
/// tag would make the client misread every entry after it in the frame.
pub mod kind {
    pub const LIFETIME: u8 = 16;
}

/// The A image type of a kind, where it is established (docs/activity-host-sensors.md).
pub fn a_tag(kind: u8) -> Option<&'static str> {
    match kind {
        kind::LIFETIME => Some("0x808008a3"),
        _ => None,
    }
}

/// Lifetime states (the decoded value at +0 of 0x808008A3; the wire adds the bias of one).
pub mod lifetime {
    pub const PREGAME: i64 = 1;
    pub const ACTIVE: i64 = 3;
    pub const CINEMATIC: i64 = 4;
    pub const RESULTS: i64 = 6;
    pub const ENDED: i64 = 7;
    pub const ENDED_CINEMATIC: i64 = 8;
}

#[derive(Clone, Debug)]
struct Row {
    a: Value,
    dirty: bool,
}

/// The host's copy of a world's rows and the frames that carry them.
pub struct RowTable {
    gen: u8,
    rows: BTreeMap<RowKey, Row>,
    /// Declared by the world but not sent (no established A layout).
    held: Vec<RowKey>,
    first_frame: Option<Instant>,
    last_frame: Option<Instant>,
    /// The client's first sense of this world arrived: deltas from now on.
    in_world: bool,
    lifetime_row: Option<RowKey>,
    senses: u32,
    ready: bool,
}

impl RowTable {
    /// `declared`: every row the world's loaded bundles declare. `lifetime`: the activity's
    /// lifetime row, if the world has one.
    pub fn new(gen: u8, declared: &[RowKey]) -> Self {
        let mut rows = BTreeMap::new();
        let mut held = Vec::new();
        let mut lifetime_row = None;
        for &k in declared {
            match a_tag(k.kind) {
                Some(_) => {
                    if k.kind == kind::LIFETIME && lifetime_row.is_none() {
                        lifetime_row = Some(k);
                    }
                    rows.insert(k, Row { a: Value::Struct(Vec::new()), dirty: true });
                }
                None => held.push(k),
            }
        }
        RowTable { gen, rows, held, first_frame: None, last_frame: None, in_world: false, lifetime_row, senses: 0, ready: false }
    }

    pub fn held(&self) -> &[RowKey] {
        &self.held
    }
    pub fn sent_rows(&self) -> usize {
        self.rows.len()
    }
    pub fn ready(&self) -> bool {
        self.ready
    }

    /// Set the activity lifetime state. Returns false if the world has no lifetime row.
    pub fn set_lifetime(&mut self, state: i64) -> bool {
        let Some(k) = self.lifetime_row else { return false };
        let row = self.rows.get_mut(&k).expect("lifetime row is in the table");
        row.a = Value::Struct(vec![Some(Value::Int(state))]);
        row.dirty = true;
        info!("sensor: lifetime {:#010x}/{}/{} -> {state}", k.group, k.kind, k.index);
        true
    }

    /// The next frame to send, if one is due at `now`.
    pub fn tick(&mut self, now: Instant) -> Option<Vec<u8>> {
        let first = *self.first_frame.get_or_insert(now);
        let stamp = (now.duration_since(first).as_millis() / TICK.as_millis()) as u32;
        let since = self.last_frame.map(|t| now.duration_since(t));
        let frame = if !self.in_world {
            // until the client is in the world, the whole list, again and again
            if since.is_some_and(|d| d < FULL_LIST_RETRY) {
                return None;
            }
            let keys: Vec<RowKey> = self.rows.keys().copied().collect();
            self.encode(stamp, true, &keys)
        } else {
            let keys: Vec<RowKey> = self.rows.iter().filter(|(_, r)| r.dirty).map(|(k, _)| *k).collect();
            if keys.is_empty() {
                if since.is_some_and(|d| d < HEARTBEAT_AFTER) {
                    return None;
                }
                self.encode(stamp, false, &[])
            } else {
                self.encode(stamp, false, &keys)
            }
        };
        for r in self.rows.values_mut() {
            r.dirty = false;
        }
        self.last_frame = Some(now);
        Some(frame)
    }

    fn encode(&self, stamp: u32, init: bool, keys: &[RowKey]) -> Vec<u8> {
        encode_frame(self.gen, stamp, init, keys.iter().map(|k| (*k, &self.rows[k].a)))
    }

    /// A message 6 from the client. Returns true when it made the client ready.
    pub fn on_sense(&mut self, data: &[u8]) -> bool {
        let Some(s) = parse_sense_header(data) else { return false };
        if s.gen != self.gen {
            info!("sensor: sense for gen {} (table gen {}) ignored", s.gen, self.gen);
            return false;
        }
        self.senses += 1;
        if s.initial || !self.in_world {
            if !self.in_world {
                info!("sensor: the client's first sense ({} entries) - in the world, deltas from now", if s.has_entries { "with" } else { "no" });
            }
            if s.initial && self.in_world {
                // a new world on the same table: send it all again
                for r in self.rows.values_mut() {
                    r.dirty = true;
                }
            }
            self.in_world = true;
            return false;
        }
        if s.has_entries && !self.ready {
            // Stand-in for the scripts' all_players_are_ready(): the client reporting a change
            // after its first sense. The live host copied the player bundle's B into its A
            // about 0.6 s after the first senses; that copy is not decoded yet.
            self.ready = true;
            info!("sensor: sense #{} with entries - player ready", self.senses);
            return true;
        }
        false
    }
}

/// Encode one message 5 frame.
pub fn encode_frame<'a>(gen: u8, stamp: u32, init: bool, entries: impl Iterator<Item = (RowKey, &'a Value)>) -> Vec<u8> {
    let mut w = BitWriter::default();
    w.bits(gen as u64, 8);
    w.bit(false); // no authority block
    w.bits(stamp as u64, 32);
    w.bit(init);
    for (k, a) in entries {
        let tag = a_tag(k.kind).expect("only rows with an A tag are in the table");
        w.bit(true);
        invest::encode(&mut w, TYPE_NAME, &name_value(k));
        let mut body = BitWriter::default();
        body.bit(true); // fresh
        body.bit(true); // image present
        invest::encode(&mut body, tag, a);
        // no B tag on the kinds written here
        let bits = body.bit_len();
        w.bits(bits as u64, 32);
        w.append(&body.finish(), bits);
    }
    w.bit(false);
    w.finish()
}

fn name_value(k: RowKey) -> Value {
    Value::Struct(vec![Some(Value::Int(k.group as i64)), Some(Value::Int(k.kind as i8 as i64)), Some(Value::Int(k.index as i16 as i64))])
}

pub struct SenseHeader {
    pub initial: bool,
    pub gen: u8,
    pub has_entries: bool,
}

pub fn parse_sense_header(data: &[u8]) -> Option<SenseHeader> {
    if data.len() < 2 {
        return None;
    }
    let mut r = BitReader::new(data);
    let initial = r.bit();
    let gen = r.bits(8) as u8;
    let _reserved = r.bit();
    let has_entries = r.bit();
    (!r.overrun).then_some(SenseHeader { initial, gen, has_entries })
}

// ---- the world's declared rows --------------------------------------------------------------

/// World tables (stand-in input until our own tools generate them from the packages): the
/// generated tables of D1 Reimagined (third_party/p3n1cillin__d1reimagined-source/ps4/fixtures/
/// 56578/worlds, GPL-2.0-or-later), read at run time and never copied into this crate.
pub struct WorldTables {
    /// activity index -> (world, start slice set, activity sensor group)
    activities: BTreeMap<i32, (String, i32, u32)>,
    /// (world, slice set) -> (bubble, bundle tags)
    slice_sets: BTreeMap<(String, i32), (i32, Vec<u32>)>,
    /// bundle tag -> [(group, lookup bubble, clients (kind, index))]
    bundles: BTreeMap<u32, Vec<(u32, i32, Vec<(u8, u16)>)>>,
}

fn hex(s: &str) -> Option<u32> {
    u32::from_str_radix(s.trim_start_matches("0x"), 16).ok()
}

fn tsv(path: &std::path::Path) -> std::io::Result<Vec<Vec<String>>> {
    let text = std::fs::read_to_string(path)?;
    Ok(text
        .lines()
        .filter(|l| !l.starts_with('#') && !l.is_empty())
        .skip(1) // header
        .map(|l| l.split('\t').map(str::to_string).collect())
        .collect())
}

impl WorldTables {
    pub fn load(dir: &std::path::Path) -> std::io::Result<Self> {
        let mut activities = BTreeMap::new();
        for r in tsv(&dir.join("activities.tsv"))? {
            // index hash name type world start_region start_source start_public private_start sensor_group ...
            let (Some(index), Some(world), Some(start), Some(group)) = (r.first(), r.get(4), r.get(5), r.get(9)) else { continue };
            if let (Ok(index), Ok(start), Some(group)) = (index.parse(), start.parse(), hex(group)) {
                activities.insert(index, (world.clone(), start, group));
            }
        }
        let mut slice_sets = BTreeMap::new();
        for r in tsv(&dir.join("slice-sets.tsv"))? {
            // world slice_set bubble valid public region_hash descriptor static_world static_bubble global authoritative private
            if r.len() < 12 {
                continue;
            }
            let tags = r[9..12].iter().filter(|c| *c != "-").flat_map(|c| c.split(',')).filter_map(hex).collect();
            if let (Ok(ss), Ok(bubble)) = (r[1].parse(), r[2].parse()) {
                slice_sets.insert((r[0].clone(), ss), (bubble, tags));
            }
        }
        let mut bundles: BTreeMap<u32, Vec<_>> = BTreeMap::new();
        for r in tsv(&dir.join("bundles.tsv"))? {
            // bundle_tag group lookup_bubble clients (KIND:INDEX:AB ...)
            if r.len() < 4 {
                continue;
            }
            let (Some(tag), Some(group), Ok(bubble)) = (hex(&r[0]), hex(&r[1]), r[2].parse()) else { continue };
            let clients = r[3]
                .split_whitespace()
                .filter_map(|c| {
                    let mut p = c.split(':');
                    Some((p.next()?.parse().ok()?, p.next()?.parse().ok()?))
                })
                .collect();
            bundles.entry(tag).or_default().push((group, bubble, clients));
        }
        Ok(WorldTables { activities, slice_sets, bundles })
    }

    /// The activity's world, start slice set and sensor group.
    pub fn activity(&self, index: i32) -> Option<(&str, i32, u32)> {
        self.activities.get(&index).map(|(w, s, g)| (w.as_str(), *s, *g))
    }

    /// Every row the client declares in `world` at `slice_set`: the slice set's bundles (rows for
    /// every bubble and for its own) and the activity's own bundle (group `activity_group`).
    pub fn rows(&self, world: &str, slice_set: i32, activity_group: u32) -> Vec<RowKey> {
        let mut out = std::collections::BTreeSet::new();
        let Some((bubble, tags)) = self.slice_sets.get(&(world.to_string(), slice_set)) else { return Vec::new() };
        let activity_tags = self.bundles.iter().filter(|(_, v)| v.iter().any(|(g, _, _)| *g == activity_group)).map(|(t, _)| *t);
        for tag in tags.iter().copied().chain(activity_tags) {
            for (group, lookup, clients) in self.bundles.get(&tag).map(Vec::as_slice).unwrap_or(&[]) {
                if *lookup == -1 || lookup == bubble {
                    out.extend(clients.iter().map(|&(kind, index)| RowKey { group: *group, kind, index }));
                }
            }
        }
        out.into_iter().collect()
    }
}

/// The world tables, loaded once: `D1B_WORLD_TABLES` if set, else `data/worlds` beside the
/// executable (the packaged build), else the repo's third_party copy (a development build).
pub fn world_tables() -> Option<&'static WorldTables> {
    static T: std::sync::OnceLock<Option<WorldTables>> = std::sync::OnceLock::new();
    T.get_or_init(|| {
        let beside_exe = std::env::current_exe().ok().and_then(|e| e.parent().map(|d| d.join("data").join("worlds")));
        let repo = std::path::PathBuf::from(concat!(env!("CARGO_MANIFEST_DIR"), "/../third_party/p3n1cillin__d1reimagined-source/ps4/fixtures/56578/worlds"));
        let dir = match std::env::var_os("D1B_WORLD_TABLES") {
            Some(d) => std::path::PathBuf::from(d),
            None => beside_exe.filter(|d| d.join("activities.tsv").is_file()).unwrap_or(repo),
        };
        match WorldTables::load(&dir) {
            Ok(t) => {
                info!("sensor: world tables from {} ({} activities)", dir.display(), t.activities.len());
                Some(t)
            }
            Err(e) => {
                tracing::warn!("sensor: no world tables at {} ({e}); no sensor rows will be sent", dir.display());
                None
            }
        }
    })
    .as_ref()
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Reads a frame the way 0x2A1C40/0x2D0CD0 do, for the kinds written here.
    fn decode(frame: &[u8]) -> (u8, u32, bool, Vec<(RowKey, Value)>) {
        let mut r = BitReader::new(frame);
        let gen = r.bits(8) as u8;
        assert!(!r.bit(), "authority block");
        let stamp = r.bits(32) as u32;
        let init = r.bit();
        let mut out = Vec::new();
        while r.bit() {
            let n = invest::decode(&mut r, TYPE_NAME);
            let Value::Struct(f) = n else { panic!() };
            let k = RowKey { group: f[0].as_ref().unwrap().int() as u32, kind: f[1].as_ref().unwrap().int() as u8, index: f[2].as_ref().unwrap().int() as u16 };
            let len = r.bits(32) as usize;
            let before = r.remaining_bits();
            assert!(r.bit(), "fresh");
            assert!(r.bit(), "image present");
            let a = invest::decode(&mut r, a_tag(k.kind).unwrap());
            assert_eq!(before - r.remaining_bits(), len, "entry length");
            out.push((k, a));
        }
        assert!(!r.overrun);
        (gen, stamp, init, out)
    }

    const LIFE: RowKey = RowKey { group: 0x4786c0e0, kind: kind::LIFETIME, index: 3 };

    #[test]
    fn heartbeat_is_six_bytes() {
        assert_eq!(encode_frame(0, 45, false, std::iter::empty()).len(), 6);
    }

    #[test]
    fn full_list_then_deltas() {
        let declared = [LIFE, RowKey { group: 0x992bb471, kind: 6, index: 1 }];
        let mut t = RowTable::new(0, &declared);
        assert_eq!(t.held(), &[declared[1]]);
        t.set_lifetime(lifetime::PREGAME);
        let t0 = Instant::now();
        let (gen, stamp, init, e) = decode(&t.tick(t0).unwrap());
        assert_eq!((gen, stamp, init), (0, 0, true));
        assert_eq!(e[0].0, LIFE);
        let Value::Struct(f) = &e[0].1 else { panic!() };
        assert_eq!(f[0].as_ref().unwrap().int(), lifetime::PREGAME);
        // not in the world yet: the full list again after a second, not before
        assert!(t.tick(t0 + Duration::from_millis(500)).is_none());
        let (_, stamp, init, _) = decode(&t.tick(t0 + Duration::from_millis(1000)).unwrap());
        assert_eq!((stamp, init), (10, true));
        // first sense: in the world; nothing changed -> heartbeat after 3 s
        assert!(!t.on_sense(&[0b1000_0000, 0b0000_0000]));
        assert!(t.tick(t0 + Duration::from_millis(1100)).is_none());
        let (_, _, init, e) = decode(&t.tick(t0 + Duration::from_millis(4000)).unwrap());
        assert!(!init && e.is_empty());
        // a change goes out at the next tick as a delta
        t.set_lifetime(lifetime::ACTIVE);
        let (_, stamp, init, e) = decode(&t.tick(t0 + Duration::from_millis(4100)).unwrap());
        assert_eq!((stamp, init, e.len()), (41, false, 1));
        let Value::Struct(f) = &e[0].1 else { panic!() };
        assert_eq!(f[0].as_ref().unwrap().int(), lifetime::ACTIVE);
    }

    #[test]
    fn ready_on_a_later_sense_with_entries() {
        let mut t = RowTable::new(3, &[LIFE]);
        // header: initial, gen 3, reserved, present
        let sense = |initial: bool, entries: bool| {
            let mut w = BitWriter::default();
            w.bit(initial);
            w.bits(3, 8);
            w.bit(false);
            w.bit(entries);
            w.finish()
        };
        assert!(!t.on_sense(&sense(true, true)));
        assert!(!t.on_sense(&sense(false, false)));
        assert!(t.on_sense(&sense(false, true)));
        assert!(t.ready());
    }

    #[test]
    fn name_is_55_bits() {
        let mut w = BitWriter::default();
        invest::encode(&mut w, TYPE_NAME, &name_value(LIFE));
        assert_eq!(w.bit_len(), 55);
    }
}

#[cfg(test)]
mod world_tests {
    use super::*;

    /// The derivation against the client's own list for A Guardian Rises at slice set 113, read
    /// from the running client (D1 Reimagined's mission/sensor-clients-act_cosmo_m0_highway-r113-
    /// cine.txt: 24 rows). Skipped where the third_party copy is absent.
    #[test]
    fn prologue_rows_match_the_client() {
        let Some(t) = world_tables() else { return };
        let (world, start, group) = t.activity(164).expect("activity 164");
        assert_eq!((world, start, group), ("act_cosmo_m0_highway", 113, 0x4786c0e0));
        let rows = t.rows(world, start, group);
        let client = std::fs::read_to_string(concat!(
            env!("CARGO_MANIFEST_DIR"),
            "/../third_party/p3n1cillin__d1reimagined-source/ps4/fixtures/56578/mission/sensor-clients-act_cosmo_m0_highway-r113-cine.txt"
        ))
        .unwrap();
        let mut theirs: Vec<RowKey> = client
            .lines()
            .filter(|l| !l.starts_with('#') && !l.trim().is_empty())
            .map(|l| {
                let p: Vec<&str> = l.split_whitespace().collect();
                RowKey { group: hex(p[0]).unwrap(), kind: hex(p[1]).unwrap() as u8, index: p[2].parse().unwrap() }
            })
            .collect();
        theirs.sort();
        assert_eq!(rows, theirs);
        assert!(rows.contains(&RowKey { group, kind: kind::LIFETIME, index: 3 }));
    }
}
