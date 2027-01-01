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
use std::collections::{BTreeMap, BTreeSet};
use std::time::{Duration, Instant};
use tracing::info;

pub const HOST_SENSOR_AUTH_UPDATE: u32 = 5;
pub const CLIENT_SENSOR_SENSE_UPDATE: u32 = 6;

const TYPE_NAME: &str = "0x808004b1";
/// The sensor authority table (0x2A1C40 copies it to world +0xA88): u32, then 65 blocks of
/// {u8[8] machine, u16 seq, bool applied} (0x80800B83).
const TYPE_AUTHORITY: &str = "0x80800cf7";
pub const AUTHORITY_BLOCKS: usize = 65;
/// The world domain block, granted with the bubbles' blocks at a join.
const DOMAIN_BLOCK: usize = 64;

/// The host's tick: stamps count 10 Hz ticks from the first frame of a table.
pub const TICK: Duration = Duration::from_millis(100);
/// Idle frames after this long without another one.
/// How long rows declared in the world go out in full lists (a slice set loads in seconds).
const DECLARE_WINDOW: Duration = Duration::from_secs(20);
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
    /// The activity's scoreboard (0x808008D0): crate::scoreboard.
    pub const SCOREBOARD: u8 = 15;
    /// `hard_wipe_globals`: whether the party is in a darkness zone, and the countdown to a wipe
    pub const HARD_WIPE: u8 = 34;
    /// A cinematic (0x8080254D).
    pub const CINEMATIC: u8 = 6;
    /// A player trigger volume (0x80800463 {bool enabled, i32 arming}).
    pub const PLAYER_TRIGGER: u8 = 29;
    /// The activity's player bundles (one per player slot; the mission's players[0] is sub 5).
    pub const PLAYER_BUNDLE: u8 = 12;
    pub const LIFETIME: u8 = 16;
    /// A sequence (A 0x808029A1): dialogue and scripted beats.
    pub const SEQUENCE: u8 = 5;
    /// An object (A 0x808007D9): a prop, a device, a pickup.
    pub const OBJECT: u8 = 4;
    /// A named squad member (A 0x80800868, B 0x808005D9).
    pub const ACTOR: u8 = 2;
    /// Who is in a volume (A 0x808006EB: a player filter; B 0x808005C3: any, all, how many).
    pub const PLAYER_MONITOR: u8 = 28;
    /// A squad (A 0x8080071E; B 0x80800357, whose +0x0C counts the members in the squad's firing area, not the
    /// living: squads::Sense).
    pub const SQUAD: u8 = 1;
    /// An AI objective (A 0x808004FA): the tasks squads are given (crate::squads).
    pub const OBJECTIVE: u8 = 3;
    /// A player objective (A 0x80802A1B): crate::objectives.
    pub const PLAYER_OBJECTIVE: u8 = 32;
    /// A device (A 0x80803217): content's own door, bridge or lift, which the scripts only move.
    pub const DEVICE: u8 = 22;
    /// A trigger group (A 0x8080040E): a trigger volume's effect.
    pub const TRIGGER_GROUP: u8 = 30;
    /// What enemies of a kind drop for a patrol's mission (A 0x80802317).
    pub const LOOT: u8 = 35;
    /// Points by content alone: what an ability is aimed at (`action_point`) and a path's (`control_point_set`).
    pub const POINTS: u8 = 45;
    pub const PLACED_POINTS: u8 = 56;
}

/// The group of the game's global sensor bundle (0x80B4600F and others in the tables): the
/// story missions' lifetime and player bundles, and the patrols' private players.
pub const GLOBAL_GROUP: u32 = 0x4786_C0E0;
/// FNV-1 of the empty string: the client's "no hash".
pub const NONE_HASH: i64 = 0x811c_9dc5;

/// The A image type of a kind, where it is established (docs/activity-host-sensors.md).
pub fn a_tag(kind: u8) -> Option<&'static str> {
    match kind {
        kind::LIFETIME => Some("0x808008a3"),
        kind::PLAYER_BUNDLE => Some("0x808022a5"),
        kind::CINEMATIC => Some("0x8080254d"),
        kind::PLAYER_TRIGGER => Some("0x80800463"),
        kind::OBJECT => Some(OBJECT_TYPE),
        kind::SQUAD => Some(SQUAD_TYPE),
        kind::OBJECTIVE => Some(crate::squads::OBJECTIVE_TYPE),
        kind::SEQUENCE => Some(SEQUENCE_TYPE),
        kind::ACTOR => Some(MEMBER_TYPE),
        kind::PLAYER_MONITOR => Some("0x808006eb"),
        kind::PLAYER_OBJECTIVE => Some(crate::objectives::TYPE),
        kind::TRIGGER_GROUP => Some(TRIGGER_GROUP_TYPE),
        kind::DEVICE => Some(DEVICE_TYPE),
        kind::LOOT => Some(LOOT_TYPE),
        kind::SCOREBOARD => Some(crate::scoreboard::TYPE),
        kind::HARD_WIPE => Some(HARD_WIPE_TYPE),
        _ => None,
    }
}

/// The hard-wipe globals' A type.
pub const HARD_WIPE_TYPE: &str = "0x808004a4";

/// The hard-wipe globals: `+0` a darkness zone (nobody comes back by themselves in the bubble the lifetime names,
/// `003d5f90`), `+1` set with it, as the live host's row had it; from `+4` the countdown on the client's screen, which
/// runs while its first byte is set (`0010bcb0`): what is left is the length at `+0x14` less the time since the start
/// at `+0x18` (`0012d360`), both in the frame stamp's tenths of a second. `countdown`: (start, length).
pub fn hard_wipe_value(dark: bool, countdown: Option<(u32, i64)>) -> Value {
    let int = |v: i64| Some(Value::Int(v));
    let (start, length) = countdown.unwrap_or_default();
    Value::Struct(vec![
        Some(Value::Bool(dark)),
        Some(Value::Bool(dark)),
        int(0),
        Some(Value::Struct(vec![
            Some(Value::Bool(countdown.is_some())),
            int(i32::MIN as i64),
            int(i32::MAX as i64),
            int(0),
            int(length),
            int(start as i64),
            Some(Value::Float(1.0)),
        ])),
    ])
}

/// What the lifetime says besides its state: the running phase and where players come back.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct LifetimeNotes {
    /// the running phase: its place among the mission's, its name's hash and its bubble. The bubble is what a darkness
    /// zone holds in (`003d5f90`)
    pub phase: Option<(usize, u32, i32)>,
    /// the slice set and the name of the spawn points to come back at (`0010cb60`)
    pub respawn: Option<(i32, u32)>,
    /// the phase is a darkness zone: the rule that nobody comes back by themselves in one is on
    pub dark: bool,
}

/// The activity rule that nobody respawns in a darkness zone (`00412800` asks for it before `003d5f90`). The raids' game
/// mode has it on; a story mission's leaves it to the activity host, which gives rules with the lifetime.
const DARKNESS_RESTRICTS_RESPAWN: u32 = 0x7005_EBAE;
/// A yes-or-no rule's value.
const RULE_SWITCH_TYPE: i64 = 0x8080_0004;

/// An object's A type and the typed value of a device command in its command list.
pub const OBJECT_TYPE: &str = "0x808007d9";
pub const DEVICE_COMMAND_TYPE: u32 = 0x8080_279A;
/// The typed value of an interactable's command in an object's command list, and of its latch in the
/// object's sense.
pub const INTERACTABLE_COMMAND_TYPE: u32 = 0x8080_2140;
pub const INTERACTABLE_SENSE_TYPE: i64 = 0x8080_2021;
/// What makes an object one a player can pick up (an empty command), and what its sense then says of the carrier
/// (D1 Reimagined's, row_encoders.rs; no object has been carried here yet).
pub const CARRY_COMMAND_TYPE: u32 = 0x8080_063A;
pub const CARRY_SENSE_TYPE: i64 = 0x8080_0478;

/// The marker over an object (`003c89f0`): {shown, the filter of who sees it, its kind, a faction, a number, two distances}. The
/// beacons of a patrol have kind 18, whose picture goes by the number: the kind of mission.
pub const MARKER_COMMAND_TYPE: u32 = 0x8080_2BA1;
pub const LOOT_TYPE: &str = "0x80802317";
pub const SQUAD_TYPE: &str = "0x8080071e";
pub const MEMBER_TYPE: &str = "0x80800868";
pub const SEQUENCE_TYPE: &str = "0x808029a1";
pub const TRIGGER_GROUP_TYPE: &str = "0x8080040e";

/// The facts sequence and object rows' host definitions give a host (tools/packages/sensor_hosts.py).
struct HostTables {
    /// how long a sequence lasts in seconds: 0 has no end, None has nothing to play
    sequences: BTreeMap<RowKey, Option<f32>>,
    /// the object rows with each identifier the client's `interaction` incident can carry
    identifiers: BTreeMap<u32, Vec<RowKey>>,
    /// objects the client neither senses nor names: nothing it sends says one was used
    silent: BTreeSet<RowKey>,
    /// what the incident of a pickup calls each loot row's drops
    loot: BTreeMap<RowKey, u32>,
}

fn host_tables() -> &'static HostTables {
    static T: std::sync::OnceLock<HostTables> = std::sync::OnceLock::new();
    T.get_or_init(|| {
        let rows = |text: &'static str, kind| {
            text.lines().filter(|l| l.starts_with("0x")).map(move |l| {
                let f: Vec<&str> = l.split('\t').collect();
                (RowKey { group: hex(f[0]).expect("group"), kind, index: f[1].parse().expect("index") }, f[2], f.get(3) == Some(&"1"))
            })
        };
        let mut sequences = BTreeMap::new();
        for (k, s, _) in rows(include_str!("../../analysis/ps4-0133/worlds/sequences.tsv"), kind::SEQUENCE) {
            // where two tags of a group disagree, the longer: a script that waits for it hears all of it
            let s: Option<f32> = (s != "-").then(|| s.parse().expect("seconds"));
            let e = sequences.entry(k).or_insert(s);
            if s > *e {
                *e = s;
            }
        }
        let mut identifiers: BTreeMap<u32, Vec<RowKey>> = BTreeMap::new();
        let mut silent = BTreeSet::new();
        let mut heard = BTreeSet::new();
        for (k, id, sensed) in rows(include_str!("../../analysis/ps4-0133/worlds/objects.tsv"), kind::OBJECT) {
            if id != "-" {
                identifiers.entry(hex(id).expect("identifier")).or_default().push(k);
            }
            // (an object can have a line for each of its group's tags)
            if id == "-" && !sensed { &mut silent } else { &mut heard }.insert(k);
        }
        silent.retain(|k| !heard.contains(k));
        let loot = rows(include_str!("../../analysis/ps4-0133/worlds/loot.tsv"), kind::LOOT).map(|(k, id, _)| (k, hex(id).expect("identifier"))).collect();
        HostTables { sequences, identifiers, silent, loot }
    })
}

/// How long a sequence lasts, in seconds: None when the packages have no such row, Some(None) when it has
/// nothing to play, Some(Some(0.0)) when it does not end by itself.
pub fn sequence_length(k: RowKey) -> Option<Option<f32>> {
    host_tables().sequences.get(&k).copied()
}

/// The object rows that go by this identifier.
pub fn identified(id: u32) -> &'static [RowKey] {
    host_tables().identifiers.get(&id).map_or(&[], Vec::as_slice)
}

/// The identifier of an object row's definition, where it has one.
pub fn identifier_of(object: RowKey) -> Option<u32> {
    host_tables().identifiers.iter().find(|(_, rows)| rows.contains(&object)).map(|(id, _)| *id)
}

/// The identifier of what a loot row's enemies drop.
pub fn loot_identifier(row: RowKey) -> Option<u32> {
    host_tables().loot.get(&row).copied()
}

/// A loot row's value: whether its enemies drop now. A higher `epoch` also takes away what still lies about (`00406320`).
pub fn loot_value(drops: bool, epoch: i64) -> Value {
    let none = Value::Struct(vec![Some(Value::Int(NONE_HASH)), Some(Value::Int(-1)), Some(Value::Int(-1))]);
    Value::Struct(vec![Some(Value::Bool(drops)), Some(none), Some(Value::Int(epoch))])
}

/// Whether the client can say that a player used this object: in its sense or by its identifier.
pub fn use_is_reported(object: RowKey) -> bool {
    !host_tables().silent.contains(&object)
}

/// What the scripts have done to a sequence.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct SequenceState {
    /// when it was last started, in host frame stamps
    pub start: u32,
    /// counts starts, 1 to 0xFE
    pub step: u8,
    pub playing: bool,
    /// its first switch (set_switch_mask), where a script set it
    pub switch: Option<u32>,
}

impl SequenceState {
    pub fn play(&mut self, stamp: u32) {
        self.step = if self.step >= 0xFE { 1 } else { self.step + 1 };
        (self.start, self.playing) = (stamp, true);
    }

    pub fn stop(&mut self) {
        (self.playing, self.switch) = (false, None);
    }

    /// The A value (`0x808029A1`, 32 bytes), as the client applies it (`0040ce50`): `+0` the start; `+4` the step: a
    /// new one ends what plays and plays the sequence anew, 0xFF only ends it; `+8` how many switches are set, up to
    /// three, with a mask for each from `+0xc`: the highest bit set is the state the switch takes (`0040e050`,
    /// `0008fa00`), at once and without a new start; `+0x18` the target (none).
    pub fn value(&self) -> Value {
        let mut b = vec![0u8; 32];
        let (start, step) = if self.playing { (self.start & 0x7FFF_FFFF, self.step) } else { (u32::MAX, 0xFF) };
        b[0..4].copy_from_slice(&start.to_le_bytes());
        b[4] = step;
        if let Some(mask) = self.switch {
            b[8] = 1;
            b[0xC..0x10].copy_from_slice(&mask.to_le_bytes());
        }
        none_ref(&mut b, 0x18);
        invest::from_image(SEQUENCE_TYPE, &b)
    }
}

pub const DEVICE_TYPE: &str = "0x80803217";

/// A device row's A value (`0x80803217`, 24 bytes): three channels {f32 value, i16 stamp, bool snap}. The client
/// (`004040f0`) takes a channel's value when its stamp is above 0 and above the last one the object has had
/// (`005d3eb0`): the first is the position, and the other two (`005d3d90`, `005d3e20`), an object's channels 0 and 1, are
/// left alone with a stamp of 0.
pub fn device_value(position: f32, stamp: i16, snap: bool) -> Value {
    let mut b = vec![0u8; 24];
    b[0..4].copy_from_slice(&position.to_le_bytes());
    b[4..6].copy_from_slice(&stamp.to_le_bytes());
    b[6] = snap.into();
    invest::from_image(DEVICE_TYPE, &b)
}

/// A trigger group's A value (`0x8080040E`, 12 bytes): `+0` a trigger volume row, `+8` 1 on, 0 off (-1 nothing). The
/// client makes the volume's own effect, such as the killing of who is in it, or takes it away (`0012c920`,
/// `0012f1f0`, `0012eed0`).
pub fn trigger_group_value(volume: RowKey, on: bool) -> Value {
    let mut b = vec![0u8; 12];
    b[0..4].copy_from_slice(&volume.group.to_le_bytes());
    b[4] = volume.kind;
    b[6..8].copy_from_slice(&volume.index.to_le_bytes());
    b[8] = on.into();
    invest::from_image(TRIGGER_GROUP_TYPE, &b)
}

/// Write "no row" at `at` of an image: the empty hash, kind and index -1.
pub fn none_ref(b: &mut [u8], at: usize) {
    b[at..at + 4].copy_from_slice(&(NONE_HASH as u32).to_le_bytes());
    b[at + 4] = 0xFF;
    b[at + 6..at + 8].copy_from_slice(&(-1i16).to_le_bytes());
}

/// Where the scripts have sent an object's device, and how often: the client goes to a position when the count
/// rises, at once when that of the snaps does too.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct Device {
    pub moves: i64,
    pub snaps: i64,
    pub position: f32,
    /// its first channel, how often it was set and to what: 1 where nobody did
    pub powered: i64,
    pub power: f32,
}

/// The marker over an object: whether it is on the screen, its kind and its number (-1: as the content has them).
#[derive(Clone, Copy, Debug, PartialEq)]
pub struct Marker {
    pub shown: bool,
    pub kind: i64,
    pub number: i64,
}

/// What the scripts have done to an object.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct ObjectState {
    /// counts creations (the client re-creates an object whose incarnation changes)
    pub incarnation: i64,
    pub present: bool,
    pub device: Option<Device>,
    /// whether players may use it: everyone (enable_all_players) or nobody; None: the scripts never said
    pub enabled: Option<bool>,
    /// how often that was said again: another number is another use
    pub arming: i64,
    pub marker: Option<Marker>,
    /// players may pick it up and carry it (make_carryable)
    pub carryable: bool,
}

/// An object's A value (`0x808007D9`): `+0` incarnation, `+4` device revision, `+8` present,
/// `+0xC` a row reference (none), `+0x20` a command list (`0x80804117`: a count, up to three
/// typed values). A device that has been moved carries one device command (`0x8080279A`): three channels
/// {i32 moves, i32 snaps, f32 value}. The client (`005d33a0`) takes a channel's value when its moves rise above
/// those it has had, and goes there at once instead of moving when the snaps have risen too. Channel 2 is the
/// position (`005d2920`); the other two (`005d26c0`, `005d27f0`) are left where they are, with the values the live
/// host sent (1 and 0: D1 Reimagined's reading of a capture, ps4-56578-agr-audit-2026-11-07.md).
///
/// An interactable carries `0x80802140` {i8 mode, a player filter's row, i32 latch stamp, latch}. The client
/// (`003c67b0`) keeps mode == 1 as "closed" and the filter; who may use the object is (not closed) xor (the
/// filter, where there is one, holds the player) (`003c5550`). So mode 2 without a filter is everyone, and
/// only an object with this command reports its use (`003c6f50`).
pub fn object_value(o: &ObjectState) -> Value {
    let int = |v: i64| Some(Value::Int(v));
    let none_ref = Value::Struct(vec![int(NONE_HASH), int(-1), int(-1)]);
    let typed = |ty: u32, fields: Vec<Option<Value>>| Some(Value::Struct(vec![int(ty as i64), Some(Value::Struct(fields))]));
    let mut commands = Vec::new();
    if let Some(open) = o.enabled {
        commands.push(typed(INTERACTABLE_COMMAND_TYPE, vec![int(if open { 2 } else { 1 }), Some(none_ref.clone()), int(o.arming), Some(Value::Bool(false))]));
    }
    if let Some(d) = o.device {
        let channel = |moves, snaps, value| [int(moves), int(snaps), Some(Value::Float(value))];
        commands.push(typed(DEVICE_COMMAND_TYPE, [channel(d.powered, 0, if d.powered > 0 { d.power } else { 1.0 }), channel(0, 0, 0.0), channel(d.moves, d.snaps, d.position)].concat()));
    }
    if o.carryable {
        commands.push(typed(CARRY_COMMAND_TYPE, Vec::new()));
    }
    // (the list has three places)
    if let Some(m) = o.marker.filter(|_| commands.len() < 3) {
        let far = Some(Value::Float(0.0));
        commands.push(typed(MARKER_COMMAND_TYPE, vec![Some(Value::Bool(m.shown)), Some(none_ref.clone()), int(m.kind), int(NONE_HASH), int(m.number), far.clone(), far]));
    }
    let commands = Value::Struct(vec![int(commands.len() as i64), Some(Value::Array(commands))]);
    Value::Struct(vec![
        int(o.incarnation.max(1)),
        int(o.device.map_or(0, |d| d.moves + d.powered)),
        Some(Value::Bool(o.present)),
        Some(none_ref),
        Some(commands),
    ])
}

/// The value a live mission host gave a row of `kind` that nothing had set yet, where it is
/// known; other rows go out value-less (the client's default). A default is not neutral: the
/// client's zero value of a cinematic names row {0, 0, 0} and is not idle, and its zero trigger
/// is disabled and never fires. Both images are the live A Guardian Rises host's (first
/// gameplay frame, as recorded in D1 Reimagined's fixtures, facts re-derived from the type
/// layouts here).
pub fn idle_value(kind: u8) -> Option<Value> {
    let int = |v: i64| Some(Value::Int(v));
    let b = |v: bool| Some(Value::Bool(v));
    match kind {
        // {i32 0, u32 2 (done), bool, bool, no row named {none, -1, -1}, i8 -1}
        kind::CINEMATIC => Some(Value::Struct(vec![
            int(0),
            int(2),
            b(false),
            b(false),
            Some(Value::Struct(vec![int(NONE_HASH), int(-1), int(-1)])),
            int(-1),
        ])),
        // enabled, arming 0
        kind::PLAYER_TRIGGER => Some(Value::Struct(vec![b(true), int(0)])),
        // No player filter: every player counts (`00129a00`). A zero name is not "no row" (`001076c0`), and
        // a filter the client cannot find makes everyone eligible, on teams that do not exist too.
        kind::PLAYER_MONITOR => Some(Value::Struct(vec![Some(Value::Struct(vec![int(NONE_HASH), int(-1), int(-1)])), int(0)])),
        _ => None,
    }
}

/// Lifetime states (the decoded value at +0 of 0x808008A3; the wire adds the bias of one).
pub mod lifetime {
    /// nothing yet; also while a wipe puts the world back
    pub const NONE: i64 = 0;
    pub const PREGAME: i64 = 1;
    pub const ACTIVE: i64 = 3;
    pub const CINEMATIC: i64 = 4;
    pub const RESULTS: i64 = 6;
    pub const ENDED: i64 = 7;
    pub const ENDED_CINEMATIC: i64 = 8;

    /// e_activity_lifetime_state's names as the scripts write them.
    pub fn by_name(n: &str) -> Option<i64> {
        Some(match n {
            "pregame" => PREGAME,
            "active" => ACTIVE,
            "cinematic" => CINEMATIC,
            "results" => RESULTS,
            "ended" => ENDED,
            _ => return None,
        })
    }
}

/// A declared row: its name and whether the client's record has an A (auth) and a B (sense)
/// image (bundles.tsv `KIND:INDEX:AB`).
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord)]
pub struct Declared {
    pub key: RowKey,
    pub has_a: bool,
    pub has_b: bool,
}

#[derive(Clone, Debug)]
struct Row {
    has_a: bool,
    has_b: bool,
    /// The A value, for kinds whose layout is established; None: sent as the type's default
    /// (fresh, image absent), which clears the client's pending flag without a layout.
    a: Option<Value>,
    dirty: bool,
}

/// The host's copy of a world's rows and the frames that carry them.
pub struct RowTable {
    gen: u8,
    rows: BTreeMap<RowKey, Row>,
    /// Values set before their row was declared (a squad placed in a slice set the client has not
    /// started loading): the row takes its value when it is.
    waiting: BTreeMap<RowKey, Value>,
    /// Declared by the world but not sent (no established A layout).
    held: Vec<RowKey>,
    /// every group the client has sensed rows of
    sensed_groups: BTreeSet<u32>,
    /// how many slice sets were declared in the world: numbers the entries of `awaiting` and `unbound`
    batches: u32,
    /// (slice set, group): the groups with sensed rows of which the client has not sensed a row that slice set
    /// brought (`unbound` goes out until it does). A group's rows are spread over slice sets (A Guardian Rises'
    /// script group has rows on the highway and in the Breach), so sensing one says nothing about the others'.
    awaiting: BTreeSet<(u32, u32)>,
    /// Rows declared in the world that the client may not have bound yet. After `DECLARE_WINDOW` only these are
    /// repeated: the client applies every row a frame carries again, changed or not (`0x2D0CD0` marks it,
    /// `0x2D2F30` hands it over), and a squad's row applied again takes away its place in its task
    /// (`0x1046B0`, squad +0x3F0 = -1), so that it is given the best one afresh (`0x173820`) instead of
    /// keeping the one it has.
    unbound: BTreeMap<RowKey, u32>,
    first_frame: Option<Instant>,
    last_frame: Option<Instant>,
    /// The client's first sense of this world arrived: deltas from now on.
    in_world: bool,
    lifetime_row: Option<RowKey>,
    lifetime: i64,
    notes: LifetimeNotes,
    /// The activity bundle's group key in the tables. The client names every row by its own
    /// bundle's group, as the tables do: rows are never renamed.
    activity_group: u32,
    /// The join grant: the joining client's machine id and the world's bubble count. Sent with
    /// every full list; the walker dispatches a row's value only on a machine that owns it.
    authority: Option<(Value, usize)>,
    /// Which grant this is: the client takes one when its number is new (`002a1ab0`), and loses what it had with the
    /// world it leaves.
    grants: u16,
    /// The next frame is a full list (init 1) even though the client is in the world.
    full_again: bool,
    /// Rows were declared after the client entered the world (a slice set it is moving to): full
    /// lists once per FULL_LIST_RETRY until then, so each row is named after the client binds it
    /// (a row it has bound but never seen named stays pending and blocks every apply).
    full_until: Option<Instant>,
    /// The joining player's bundle row (set_player).
    player_row: Option<RowKey>,
    /// the client's bundle says its Guardian can spawn
    spawn_ready: bool,
    senses: u32,
    ready: bool,
}

impl RowTable {
    /// Every row key the table holds or holds back.
    pub fn knows(&self, key: &RowKey) -> bool {
        self.rows.contains_key(key) || self.held.contains(key)
    }

    /// The groups the table's rows are named by.
    pub fn groups(&self) -> std::collections::BTreeSet<u32> {
        self.rows.keys().chain(self.held.iter()).map(|k| k.group).collect()
    }

    /// `declared`: every row the world's loaded bundles declare.
    pub fn new(gen: u8, declared: &[Declared], activity_group: u32) -> Self {
        let mut rows = BTreeMap::new();
        let mut held = Vec::new();
        // the activity's own lifetime, which is the one the client reads; a world's global bundle declares one too, and the
        // first by name was that one on Mars and Venus: their players never spawned (B0382)
        let lifetimes = || declared.iter().filter(|d| d.key.kind == kind::LIFETIME && d.has_a).map(|d| d.key);
        let lifetime_row = lifetimes().find(|k| k.group == activity_group).or_else(|| lifetimes().next());
        for d in declared {
            let k = d.key;
            if a_tag(k.kind).is_none() {
                held.push(k);
            }
            let a = if d.has_a { idle_value(k.kind) } else { None };
            rows.insert(k, Row { has_a: d.has_a, has_b: d.has_b, a, dirty: true });
        }
        RowTable {
            gen,
            rows,
            waiting: BTreeMap::new(),
            held,
            sensed_groups: BTreeSet::new(),
            batches: 0,
            awaiting: BTreeSet::new(),
            unbound: BTreeMap::new(),
            first_frame: None,
            last_frame: None,
            in_world: false,
            grants: 1,
            lifetime_row,
            lifetime: 0,
            notes: LifetimeNotes::default(),
            activity_group,
            authority: None,
            full_again: false,
            full_until: None,
            player_row: None,
            spawn_ready: false,
            senses: 0,
            ready: false,
        }
    }

    /// Add the rows of a slice set the client is loading. Rows already declared keep their
    /// values; new ones start at their idle value and go out in full lists for `DECLARE_WINDOW`.
    /// Returns how many were new.
    pub fn declare(&mut self, more: &[Declared], now: Instant) -> usize {
        let mut added = Vec::new();
        for d in more {
            if self.rows.contains_key(&d.key) {
                continue;
            }
            if a_tag(d.key.kind).is_none() {
                self.held.push(d.key);
            }
            let a = if d.has_a { self.waiting.remove(&d.key).or_else(|| idle_value(d.key.kind)) } else { None };
            self.rows.insert(d.key, Row { has_a: d.has_a, has_b: d.has_b, a, dirty: true });
            added.push(d.key);
        }
        self.await_binding(&added, now);
        added.len()
    }

    /// The client is about to bind `keys` (rows of a slice set it loads, for the first time or again).
    ///
    /// A slice set's rows are bound when the client has loaded it, which can be long after it reports loading
    /// (minutes on the bench): until the client senses one of the rows it brought of each group that has sensed
    /// (B) rows, they keep going out. (In A Guardian Rises the Breach's 150 rows were still pending in the client
    /// minutes after the window.)
    pub fn await_binding(&mut self, keys: &[RowKey], now: Instant) {
        if keys.is_empty() || !self.in_world {
            return;
        }
        self.full_until = Some(now + DECLARE_WINDOW);
        self.batches += 1;
        for k in keys {
            if let Some(r) = self.rows.get(k) {
                self.unbound.insert(*k, self.batches);
                if r.has_b {
                    self.awaiting.insert((self.batches, k.group));
                }
            }
        }
    }

    /// The client named one of its rows: it has bound that one, and with it those of the same bundle.
    pub fn bound(&mut self, key: &RowKey) {
        let Some(&batch) = self.unbound.get(key) else { return };
        self.unbound.retain(|k, b| k.group != key.group || *b != batch);
        self.awaiting.remove(&(batch, key.group));
        info!("sensor: the client names {:08X}/{}/{}: the rows of its group in that slice set are bound", key.group, key.kind, key.index);
    }

    /// Grant authority blocks 0..bubbles and the domain block to `machine` (the client's 8-byte
    /// machine id from its join request), as the live hosts did at a join.
    pub fn grant(&mut self, machine: Value, bubbles: usize) {
        self.authority = Some((machine, bubbles));
    }

    /// Rows sent with their default value (no established layout).
    pub fn held(&self) -> &[RowKey] {
        &self.held
    }
    pub fn sent_rows(&self) -> usize {
        self.rows.len()
    }
    pub fn written_rows(&self) -> usize {
        self.rows.values().filter(|r| r.a.is_some()).count()
    }
    pub fn ready(&self) -> bool {
        self.ready
    }

    /// Set the activity lifetime state. Returns false if the world has no lifetime row.
    pub fn set_lifetime(&mut self, state: i64) -> bool {
        let Some(k) = self.lifetime_row else { return false };
        self.lifetime = state;
        self.send_lifetime(k);
        info!("sensor: lifetime {:#010x}/{}/{} -> {state}", k.group, k.kind, k.index);
        true
    }

    fn send_lifetime(&mut self, k: RowKey) {
        let row = self.rows.get_mut(&k).expect("lifetime row is in the table");
        row.a = Some(lifetime_value(self.lifetime, self.notes));
        row.dirty = true;
    }

    pub fn lifetime(&self) -> i64 {
        self.lifetime
    }

    /// Change what the lifetime says besides its state.
    pub fn note_lifetime(&mut self, change: impl FnOnce(&mut LifetimeNotes)) {
        let was = self.notes;
        change(&mut self.notes);
        if let Some(k) = self.lifetime_row.filter(|_| self.notes != was) {
            self.send_lifetime(k);
        }
    }

    /// Set the world's hard-wipe globals (`hard_wipe_value`), whose countdown starts now. False when it has none.
    pub fn set_hard_wipe(&mut self, dark: bool, countdown: Option<i64>, now: Instant) -> bool {
        let start = self.stamp(now);
        let Some(k) = self.rows.keys().find(|k| k.kind == kind::HARD_WIPE).copied() else { return false };
        self.set_value(k, hard_wipe_value(dark, countdown.map(|length| (start, length))))
    }

    /// Whether a row has a value, or one is waiting for it.
    pub fn has_value(&self, key: &RowKey) -> bool {
        self.waiting.contains_key(key) || self.rows.get(key).is_some_and(|r| r.a.is_some())
    }

    /// The rows of `kind` in one of `groups` that nothing has given a value.
    pub fn unset(&self, kind: u8, groups: &std::collections::HashSet<u32>) -> Vec<RowKey> {
        self.rows.iter().filter(|(k, r)| k.kind == kind && r.has_a && r.a.is_none() && groups.contains(&k.group)).map(|(k, _)| *k).collect()
    }

    /// Set a row's A value (a script's command). False when the row is not in the table, and then
    /// the value waits for it to be declared, or when it has no A.
    pub fn set_value(&mut self, key: RowKey, value: Value) -> bool {
        // a value of a kind without a type here would go out as the client's default
        if a_tag(key.kind).is_none() {
            tracing::warn!("sensor: {:08X}/{}/{}: a value of a kind that is not sent", key.group, key.kind, key.index);
            return false;
        }
        match self.rows.get_mut(&key) {
            Some(row) if row.has_a => {
                row.a = Some(value);
                row.dirty = true;
                true
            }
            Some(_) => false,
            None => {
                self.waiting.insert(key, value);
                false
            }
        }
    }

    /// Name the joining player in the first player bundle (kind 12, lowest index) of the activity
    /// group, or of the global group when the activity has none (A Guardian Rises: global 12:5,
    /// which is both; the patrols: global). Its key at
    /// value +0x40 and the gate (+9) and task 9 (+8) bytes set, the client's defaults elsewhere.
    /// The spawner links the player to the bundle whose key matches (0x1195F0), and the spawn
    /// gate (0x415700) and loading task 9 read those two bytes. `key`: the join identity's
    /// character id (+0x18), which the bundle holds byte-reversed.
    pub fn set_player(&mut self, character_id: u64) -> bool {
        let lowest = |g: u32| self.rows.keys().find(|k| k.group == g && k.kind == kind::PLAYER_BUNDLE).copied();
        let Some(k) = lowest(self.activity_group).or_else(|| lowest(GLOBAL_GROUP)) else { return false };
        let row = self.rows.get_mut(&k).expect("key from the table");
        row.a = Some(player_bundle(character_id));
        self.player_row = Some(k);
        row.dirty = true;
        info!("sensor: player bundle {:#010x}/12/{} names character {character_id:#018x}", k.group, k.index);
        true
    }

    /// Put `v` in the activity's scoreboard row. False when the world has none.
    pub fn set_scoreboard(&mut self, v: Value) -> bool {
        let Some(k) = self.rows.keys().find(|k| k.kind == kind::SCOREBOARD).copied() else { return false };
        self.set_value(k, v)
    }

    /// The cinematic rows (kind 6) of the table, in name order.
    pub fn cinematics(&self) -> Vec<RowKey> {
        self.rows.iter().filter(|(k, r)| k.kind == kind::CINEMATIC && r.has_a).map(|(k, _)| *k).collect()
    }

    /// Start or stop a cinematic row. The value's +0 is the start stamp (the host's frame
    /// stamp minus one while playing, else 0), +4 a counter that advances on each start and
    /// stop, +8 playing (D1 Reimagined's reading of the live host's plays). Returns false when
    /// the row is not there or already in that state.
    pub fn play_cinematic(&mut self, key: RowKey, playing: bool, now: Instant) -> bool {
        let stamp = self.first_frame.map_or(0, |f| (now.duration_since(f).as_millis() / TICK.as_millis()) as u32);
        let Some(row) = self.rows.get_mut(&key) else { return false };
        let Some(Value::Struct(f)) = row.a.as_mut() else { return false };
        let was = matches!(f.get(2), Some(Some(Value::Bool(true))));
        if was == playing || f.len() < 3 {
            return false;
        }
        let counter = f[1].as_ref().map_or(1, Value::int) + 1;
        f[0] = Some(Value::Int(if playing { i64::from(stamp.saturating_sub(1)) } else { 0 }));
        f[1] = Some(Value::Int(counter));
        f[2] = Some(Value::Bool(playing));
        row.dirty = true;
        info!("sensor: cinematic {:#010x}/6/{} {} (counter {counter})", key.group, key.index, if playing { "plays" } else { "stops" });
        true
    }

    /// The frame stamp at `now` (host ticks since the first frame).
    pub fn stamp(&self, now: Instant) -> u32 {
        self.first_frame.map_or(0, |f| (now.duration_since(f).as_millis() / TICK.as_millis()) as u32)
    }

    /// The next frame to send, if one is due at `now`.
    pub fn tick(&mut self, now: Instant) -> Option<Vec<u8>> {
        let first = *self.first_frame.get_or_insert(now);
        let stamp = (now.duration_since(first).as_millis() / TICK.as_millis()) as u32;
        let since = self.last_frame.map(|t| now.duration_since(t));
        let retry_due = !since.is_some_and(|d| d < FULL_LIST_RETRY);
        let in_window = self.full_until.is_some_and(|t| now < t);
        if !in_window && self.awaiting.is_empty() {
            self.unbound.clear();
        }
        let frame = if !self.in_world {
            // until the client is in the world, the whole list, again and again
            if !retry_due {
                return None;
            }
            let keys: Vec<RowKey> = self.rows.keys().copied().collect();
            self.encode(stamp, true, &keys)
        } else if std::mem::take(&mut self.full_again) || (in_window && retry_due) {
            let keys: Vec<RowKey> = self.rows.keys().copied().collect();
            self.encode(stamp, true, &keys)
        } else if !self.awaiting.is_empty() && retry_due {
            // only what the client may still have to be told, and what changed
            let keys: Vec<RowKey> = self.rows.iter().filter(|(k, r)| r.dirty || self.unbound.contains_key(k)).map(|(k, _)| *k).collect();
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
        let authority = if init { self.authority.as_ref().map(|(m, b)| authority_grant(m, *b, self.grants)) } else { None };
        encode_frame(
            self.gen,
            authority.as_ref(),
            stamp,
            init,
            keys.iter().map(|k| {
                let r = &self.rows[k];
                Entry { key: *k, has_a: r.has_a, has_b: r.has_b, a: r.a.as_ref() }
            }),
        )
    }

    /// The client's sense of its own player bundle carries what only it knows, among them its
    /// team (B +0x38, which the client copies from the player's +0x738). The spawn gate latches
    /// only when the A value's +0x38 equals it (0x4098E0), so the host takes the sensed
    /// 0x80802619 block into A, as the live host copied the bundle's B into its A. In A Guardian
    /// Rises the team is -1 (the idle value already matches); in the Tower it is 0.
    fn take_player_sense(&mut self, data: &[u8]) {
        let Some(k) = self.player_row else { return };
        let Some(sense) = parse_sense(data) else { return };
        let Some(Value::Struct(b)) = sense.entries.into_iter().find(|(n, _)| *n == k).and_then(|(_, v)| v) else { return };
        // (the first block's +0x9, which the client's own spawn test reads: 004098e0, 00415700)
        if let Some(Some(Value::Struct(f))) = b.first() {
            self.spawn_ready = matches!(f.get(3), Some(Some(Value::Bool(true))));
        }
        let Some(row) = self.rows.get_mut(&k) else { return };
        let Some(Value::Struct(a)) = row.a.as_mut() else { return };
        if a.len() > 1 && b.len() > 1 && b[1].is_some() && a[1] != b[1] {
            let team = |v: &Option<Value>| match v {
                Some(Value::Struct(f)) => f.get(2).cloned().flatten().map(|t| t.int()),
                _ => None,
            };
            info!("sensor: the client senses its player bundle: team {:?} (was {:?}); taken into A", team(&b[1]), team(&a[1]));
            a[1] = b[1].clone();
            row.dirty = true;
        }
    }

    /// A message 6 from the client. Returns true when it made the client ready.
    pub fn on_sense(&mut self, data: &[u8]) -> bool {
        let Some(s) = parse_sense_header(data) else { return false };
        if self.senses < 8 {
            info!("sensor: sense (initial {}, gen {}): first entry {:?}", s.initial, s.gen, s.first_name);
        }
        if s.gen != self.gen {
            info!("sensor: sense for gen {} (table gen {}) ignored", s.gen, self.gen);
            return false;
        }
        // which groups the client senses rows of (logged when that set changes)
        if let Some(full) = parse_sense(data) {
            let groups: BTreeSet<u32> = full.entries.iter().map(|(k, _)| k.group).collect();
            for (k, _) in &full.entries {
                self.bound(k);
            }
            if !groups.is_subset(&self.sensed_groups) {
                self.sensed_groups.extend(groups.iter().copied());
                let named: Vec<String> = self.sensed_groups.iter().map(|g| format!("{g:08X}")).collect();
                info!("sensor: the client senses rows of {} (this sense: {} entries)", named.join(", "), full.entries.len());
            }
        }
        self.senses += 1;
        self.take_player_sense(data);
        if s.initial || !self.in_world {
            if !self.in_world {
                info!("sensor: the client's first sense ({} entries): its rows are bound now; the full list goes out once more", if s.has_entries { "with" } else { "no" });
                // The first sense comes as the client enters physics_join, when it binds the
                // world's rows: frames before it named rows it could not resolve yet.
                for r in self.rows.values_mut() {
                    r.dirty = true;
                }
                self.full_again = true;
            }
            if s.initial && self.in_world {
                // a new world on the same table: grant it and send it all again
                self.grants += 1;
                self.full_again = true;
                for r in self.rows.values_mut() {
                    r.dirty = true;
                }
            }
            self.in_world = true;
            if !self.spawn_ready {
                return false;
            }
        }
        // The scripts' all_players_are_ready(): the client says in its own bundle that its Guardian can spawn, false
        // as it binds the world's rows and true once it is in the world. The live hosts went on some 0.6 s after that
        // bit. A fast client is in the world before its first sense, which then says so and is the only one (B0365).
        // (a table without the player's bundle: any later change)
        if !self.ready && (self.spawn_ready || self.player_row.is_none() && s.has_entries) {
            self.ready = true;
            info!("sensor: sense #{} - player ready", self.senses);
            return true;
        }
        false
    }
}

/// One message 5 entry.
pub struct Entry<'a> {
    pub key: RowKey,
    pub has_a: bool,
    pub has_b: bool,
    /// The A value; None sends the type's default (fresh with the image absent).
    pub a: Option<&'a Value>,
}

/// Encode one message 5 frame.
pub fn encode_frame<'a>(gen: u8, authority: Option<&Authority>, stamp: u32, init: bool, entries: impl Iterator<Item = Entry<'a>>) -> Vec<u8> {
    let mut w = BitWriter::default();
    w.bits(gen as u64, 8);
    match authority {
        None => w.bit(false),
        Some(a) => {
            w.bit(true);
            for i in 0..AUTHORITY_BLOCKS {
                w.bit(a.changed >> i & 1 == 1);
            }
            w.bit(true); // image present
            invest::encode(&mut w, TYPE_AUTHORITY, &a.table);
        }
    }
    w.bits(stamp as u64, 32);
    w.bit(init);
    for e in entries {
        w.bit(true);
        invest::encode(&mut w, TYPE_NAME, &name_value(e.key));
        let mut body = BitWriter::default();
        if e.has_a {
            body.bit(true); // fresh: reset to the type's default first (clears the pending flag)
            match (e.a, a_tag(e.key.kind)) {
                (Some(v), Some(tag)) => {
                    body.bit(true); // image present
                    invest::encode(&mut body, tag, v);
                }
                _ => body.bit(false), // image absent: the default stays
            }
        }
        if e.has_b {
            body.bit(false); // no B from the host
        }
        let bits = body.bit_len();
        w.bits(bits as u64, 32);
        w.append(&body.finish(), bits);
    }
    w.bit(false);
    w.finish()
}

/// The lifetime value (0x808008A3) in `state`, its other fields as the live hosts sent them
/// (D1 Reimagined's audited images; layout from the type here): +1 -1, +2 true, no id or name
/// at +4/+8/+0xC, the tail id (+0x4C8) and hash, +0x4D8 -1, an empty name ref at +0x4DC and an
/// empty hash at +0x4E4. A zero image is not the idle one: +2 false, ids 0.
///
/// `+0x10`: the rules it changes, each a name's hash and a typed value; the client reads its rules again when they change
/// (`0011de50`, `00417b00`). `+4`, `+8`, `+0xC`: the running phase; `+0x4C8`, `+0x4CC`: the spawn points to come back at.
pub fn lifetime_value(state: i64, notes: LifetimeNotes) -> Value {
    let int = |v: i64| Some(Value::Int(v));
    let (index, name, bubble) = notes.phase.map_or((-1, NONE_HASH, -1), |(i, n, b)| (i as i64, n as i64, b as i64));
    let (set, point) = notes.respawn.map_or((-1, NONE_HASH), |(s, p)| (s as i64, p as i64));
    Value::Struct(vec![
        int(state),
        int(-1),
        Some(Value::Bool(true)),
        int(index),
        int(name),
        int(bubble),
        notes.dark.then(|| {
            let on = Value::Struct(vec![int(RULE_SWITCH_TYPE), Some(Value::Struct(vec![Some(Value::Bool(true))]))]);
            let rule = Value::Struct(vec![int(DARKNESS_RESTRICTS_RESPAWN as i64), Some(on)]);
            Value::Struct(vec![int(1), Some(Value::Array(vec![Some(rule)]))])
        }),
        int(0),
        int(set),
        int(point),
        Some(Value::Bool(false)),
        Some(Value::Float(0.0)),
        int(-1),
        Some(Value::Struct(vec![int(NONE_HASH), int(-1), int(-1)])),
        int(NONE_HASH),
    ])
}

/// A mission player bundle image (0x808022A5) naming `character_id`.
pub fn player_bundle(character_id: u64) -> Value {
    let int = |v: i64| Some(Value::Int(v));
    Value::Struct(vec![
        // 0x80800540: i32 -1, empty hash, task 9 byte (+8), gate byte (+9)
        Some(Value::Struct(vec![int(-1), int(NONE_HASH), Some(Value::Bool(true)), Some(Value::Bool(true))])),
        // 0x80802619: the i32 at +0x38 is -1 by default
        Some(Value::Struct(vec![None, None, int(-1)])),
        // 0x80800646: the 8-byte key at +0x40, in memory order the id's bytes reversed
        Some(Value::Struct(vec![int(character_id.swap_bytes() as i64)])),
    ])
}

/// An authority table and which of its blocks changed.
pub struct Authority {
    pub changed: u128,
    pub table: Value,
}

/// The live join grant: blocks 0..bubbles and the domain block to `machine`, seq 1 the first time, not applied
/// (the client's applier 0x2A1AB0 opens a transfer on a new seq).
pub fn authority_grant(machine: &Value, bubbles: usize, seq: u16) -> Authority {
    let blocks: Vec<usize> = (0..bubbles.min(DOMAIN_BLOCK)).chain([DOMAIN_BLOCK]).collect();
    let mut changed = 0u128;
    let entries = (0..AUTHORITY_BLOCKS)
        .map(|i| {
            if blocks.contains(&i) {
                changed |= 1u128 << i;
                Some(Value::Struct(vec![Some(machine.clone()), Some(Value::Int(seq as i64)), Some(Value::Bool(false))]))
            } else {
                Some(Value::Struct(vec![None, None, Some(Value::Bool(false))]))
            }
        })
        .collect();
    Authority { changed, table: Value::Struct(vec![None, Some(Value::Array(entries))]) }
}

fn name_value(k: RowKey) -> Value {
    Value::Struct(vec![Some(Value::Int(k.group as i64)), Some(Value::Int(k.kind as i8 as i64)), Some(Value::Int(k.index as i16 as i64))])
}

/// The activity bundle's player rows (one per player slot), which the client senses.
const PLAYER_ROW_KIND: u8 = 12;

pub struct SenseHeader {
    pub initial: bool,
    pub gen: u8,
    pub has_entries: bool,
    /// The first entry's row name.
    pub first_name: Option<RowKey>,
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
    let first_name = if has_entries && r.remaining_bits() >= 55 {
        match invest::decode(&mut r, TYPE_NAME) {
            Value::Struct(f) => Some(RowKey {
                group: f.first().cloned().flatten()?.int() as u32,
                kind: f.get(1).cloned().flatten()?.int() as u8,
                index: f.get(2).cloned().flatten()?.int() as u16,
            }),
            _ => None,
        }
    } else {
        None
    };
    (!r.overrun).then_some(SenseHeader { initial, gen, has_entries, first_name })
}

/// The B (sense) value type of a row kind, as the client's records name them (D1 Reimagined's
/// reads of this build; docs/activity-host-sensors.md).
fn b_tag(kind: u8) -> Option<&'static str> {
    Some(match kind {
        0x01 => "0x80800357",
        0x02 => "0x808005d9",
        0x03 => "0x80800830",
        0x04 => "0x80800387",
        0x0c => "0x80802c30",
        0x18 => "0x8080048a",
        0x1c => "0x808005c3",
        0x27 => "0x80802b18",
        _ => return None,
    })
}

/// A message 6 decoded as far as the B types of its rows are known.
pub struct Sense {
    pub initial: bool,
    pub gen: u8,
    /// (row, B image) in order; stops before the first row whose B type is not known.
    pub entries: Vec<(RowKey, Option<Value>)>,
}

/// The squads a message 6 senses (B `0x80800357`).
pub fn squad_senses(data: &[u8]) -> Vec<(RowKey, crate::squads::Sense)> {
    let Some(sense) = parse_sense(data) else { return Vec::new() };
    sense
        .entries
        .into_iter()
        .filter(|(k, _)| k.kind == kind::SQUAD)
        .filter_map(|(k, v)| Some((k, crate::squads::Sense::read(&v?)?)))
        .collect()
}

/// A player monitor's sense (`0x808005C3`, written by `00129a00`): whether any player is in its volume
/// (`+0`) and how many (`+4`).
pub fn monitor_sense(image: &Value) -> Option<(bool, i64)> {
    let Value::Struct(f) = image else { return None };
    match (f.first()?, f.get(2)?) {
        (Some(Value::Bool(any)), Some(n)) => Some((*any, n.int())),
        _ => None,
    }
}

/// An object's sense (`0x80800387`): the incarnation it is of (`+0`), and whether that object is there and not
/// destroyed (`+4`: `00123db0` writes it as "it exists, and not `00240100`").
pub fn object_alive(image: &Value) -> Option<(i64, bool)> {
    let Value::Struct(f) = image else { return None };
    match (f.first(), f.get(1)) {
        (Some(Some(incarnation)), Some(Some(Value::Bool(alive)))) => Some((incarnation.int(), *alive)),
        _ => None,
    }
}

/// Whether an object's sense (`0x80800387`) says a player has used it: its component list (`+0x20`) then
/// holds the interactable's latch, `0x80802021` {used, stamp} (`003c6f50`, set by `003c6c10` on use).
pub fn object_used(image: &Value) -> bool {
    component_says(image, INTERACTABLE_SENSE_TYPE)
}

/// Whether an object's sense says that somebody carries it: `0x80800478` {carried, the carrier's key} among its
/// components.
pub fn object_held(image: &Value) -> bool {
    component_says(image, CARRY_SENSE_TYPE)
}

/// Whether the component of type `ty` in an object's sense begins with true.
fn component_says(image: &Value, ty: i64) -> bool {
    let Value::Struct(f) = image else { return false };
    let Some(Some(Value::Struct(list))) = f.get(4) else { return false };
    let Some(Some(Value::Array(items) | Value::Struct(items))) = list.get(1) else { return false };
    items.iter().flatten().any(|i| match i {
        Value::Struct(t) => match (t.first(), t.get(1)) {
            (Some(Some(of)), Some(Some(Value::Struct(v)))) => of.int() == ty && matches!(v.first(), Some(Some(Value::Bool(true)))),
            _ => false,
        },
        _ => false,
    })
}

/// Message 6 (writer 0x2D0640): initial bit, u8 gen, a reserved bit, then entries {present bit,
/// name 0x808004B1, B image (present bit + value, 0x2C9D20), u32 revision}.
pub fn parse_sense(data: &[u8]) -> Option<Sense> {
    let mut r = BitReader::new(data);
    let initial = r.bit();
    let gen = r.bits(8) as u8;
    let _reserved = r.bit();
    let mut entries = Vec::new();
    while r.remaining_bits() >= 56 && r.bit() {
        let Value::Struct(f) = invest::decode(&mut r, TYPE_NAME) else { break };
        let key = RowKey {
            group: f.first().cloned().flatten()?.int() as u32,
            kind: f.get(1).cloned().flatten()?.int() as u8,
            index: f.get(2).cloned().flatten()?.int() as u16,
        };
        let Some(ty) = b_tag(key.kind) else { break };
        let image = r.bit().then(|| invest::decode(&mut r, ty));
        let _revision = r.bits(32);
        if r.overrun {
            break;
        }
        entries.push((key, image));
    }
    Some(Sense { initial, gen, entries })
}

// ---- the world's declared rows --------------------------------------------------------------

/// World tables (stand-in input until our own tools generate them from the packages): the
/// generated tables of D1 Reimagined (third_party/p3n1cillin__d1reimagined-source/ps4/fixtures/
/// 56578/worlds, GPL-2.0-or-later), read at run time and never copied into this crate.
pub struct WorldTables {
    /// activity index -> (world, start slice set, activity sensor group)
    activities: BTreeMap<i32, (String, i32, u32)>,
    /// world -> bubble count
    bubbles: BTreeMap<String, usize>,
    /// (world, slice set) -> (bubble, bundle tags)
    slice_sets: BTreeMap<(String, i32), (i32, Vec<u32>)>,
    /// (world, slice set) -> its region's name hash
    regions: BTreeMap<(String, i32), u32>,
    /// bundle tag -> [(group, lookup bubble, clients (kind, index, has A, has B))]
    bundles: BTreeMap<u32, Vec<(u32, i32, Vec<(u8, u16, bool, bool)>)>>,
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
    /// `dir`: activities, worlds and slice sets; `bundles_file`: the bundle table
    /// (tools/packages/sensor_bundles.py, analysis/ps4-0133/worlds/bundles.tsv; same format as D1
    /// Reimagined's, which it reproduces for every bundle that table has).
    pub fn load(dir: &std::path::Path, bundles_file: &std::path::Path) -> std::io::Result<Self> {
        let mut activities = BTreeMap::new();
        for r in tsv(&dir.join("activities.tsv"))? {
            // index hash name type world start_region start_source start_public private_start sensor_group ...
            let (Some(index), Some(world), Some(start), Some(group)) = (r.first(), r.get(4), r.get(5), r.get(9)) else { continue };
            if let (Ok(index), Ok(start), Some(group)) = (index.parse(), start.parse(), hex(group)) {
                activities.insert(index, (world.clone(), start, group));
            }
        }
        let mut bubbles = BTreeMap::new();
        for r in tsv(&dir.join("worlds.tsv"))? {
            // world scenario_tag family private_checksum public_checksum bubble_count ...
            if let (Some(w), Some(Ok(n))) = (r.first(), r.get(5).map(|v| v.parse())) {
                bubbles.insert(w.clone(), n);
            }
        }
        let mut slice_sets = BTreeMap::new();
        let mut regions = BTreeMap::new();
        for r in tsv(&dir.join("slice-sets.tsv"))? {
            // world slice_set bubble valid public region_hash descriptor static_world static_bubble global authoritative private
            if r.len() < 12 {
                continue;
            }
            let tags = r[9..12].iter().filter(|c| *c != "-").flat_map(|c| c.split(',')).filter_map(hex).collect();
            if let (Ok(ss), Ok(bubble)) = (r[1].parse(), r[2].parse()) {
                slice_sets.insert((r[0].clone(), ss), (bubble, tags));
                regions.extend(hex(&r[5]).map(|h| ((r[0].clone(), ss), h)));
            }
        }
        let mut bundles: BTreeMap<u32, Vec<_>> = BTreeMap::new();
        for r in tsv(bundles_file)? {
            // bundle_tag group lookup_bubble clients (KIND:INDEX:AB ...)
            if r.len() < 4 {
                continue;
            }
            let (Some(tag), Some(group), Ok(bubble)) = (hex(&r[0]), hex(&r[1]), r[2].parse()) else { continue };
            let clients = r[3]
                .split_whitespace()
                .filter_map(|c| {
                    let mut p = c.split(':');
                    let (kind, index, ab) = (p.next()?.parse().ok()?, p.next()?.parse().ok()?, p.next()?.as_bytes());
                    Some((kind, index, ab.first() == Some(&b'1'), ab.get(1) == Some(&b'1')))
                })
                .collect();
            bundles.entry(tag).or_default().push((group, bubble, clients));
        }
        Ok(WorldTables { activities, bubbles, slice_sets, regions, bundles })
    }

    /// A world's bubble count.
    pub fn bubbles(&self, world: &str) -> Option<usize> {
        self.bubbles.get(world).copied()
    }

    /// The name hash (FNV-1) of a slice set's region.
    pub fn region(&self, world: &str, slice_set: i32) -> Option<u32> {
        self.regions.get(&(world.to_string(), slice_set)).copied()
    }

    /// The slice set of `world` that declares a row, for a client in `from`: another of the same bubble before any
    /// other. A cinematic of its own set is an example: the outro of A Guardian Rises is in 105, not in the hangar's 104.
    pub fn slice_set_with(&self, world: &str, activity_group: u32, k: RowKey, from: i32) -> Option<i32> {
        let sets = self.slice_sets.keys().filter(|(w, _)| w == world).map(|(_, set)| *set);
        sets.filter(|set| self.rows(world, *set, activity_group).iter().any(|r| r.key == k)).min_by_key(|set| (set >> 3 != from >> 3, *set))
    }

    /// The cinematics (kind 6) that a slice set of `world` declares and its bubble's base set does not, in name order.
    pub fn own_cinematics(&self, world: &str, set: i32) -> Vec<RowKey> {
        let of = |s: i32| self.rows(world, s, 0).into_iter().filter(|r| r.key.kind == kind::CINEMATIC && r.has_a).map(|r| r.key).collect::<Vec<_>>();
        let base = of(set & !7);
        of(set).into_iter().filter(|k| !base.contains(k)).collect()
    }

    /// The first slice set of a world whose region has this name hash.
    pub fn slice_set_of(&self, world: &str, region: u32) -> Option<i32> {
        self.regions.iter().filter(|((w, _), r)| w == world && **r == region).map(|((_, set), _)| *set).min()
    }

    /// The activity's world, start slice set and sensor group.
    pub fn activity(&self, index: i32) -> Option<(&str, i32, u32)> {
        self.activities.get(&index).map(|(w, s, g)| (w.as_str(), *s, *g))
    }

    /// Every row the client declares in `world` at `slice_set`: the slice set's bundles (rows for
    /// every bubble and for its own) and the activity's own bundle (group `activity_group`).
    /// The groups that are loaded in every slice set of a world: the activity's own and the global ones.
    pub fn everywhere(&self, world: &str, activity_group: u32) -> std::collections::BTreeSet<u32> {
        let sets = self.slice_sets.keys().filter(|(w, _)| w == world).map(|(_, s)| *s);
        let mut groups = sets.map(|s| self.rows(world, s, activity_group).into_iter().map(|d| d.key.group).collect::<std::collections::BTreeSet<_>>());
        let first = groups.next().unwrap_or_default();
        groups.fold(first, |a, b| &a & &b)
    }

    pub fn rows(&self, world: &str, slice_set: i32, activity_group: u32) -> Vec<Declared> {
        let mut out = std::collections::BTreeSet::new();
        let Some((bubble, tags)) = self.slice_sets.get(&(world.to_string(), slice_set)) else { return Vec::new() };
        let activity_tags = self.bundles.iter().filter(|(_, v)| v.iter().any(|(g, _, _)| *g == activity_group)).map(|(t, _)| *t);
        for tag in tags.iter().copied().chain(activity_tags) {
            for (group, lookup, clients) in self.bundles.get(&tag).map(Vec::as_slice).unwrap_or(&[]) {
                if *lookup == -1 || lookup == bubble {
                    out.extend(clients.iter().map(|&(kind, index, has_a, has_b)| Declared { key: RowKey { group: *group, kind, index }, has_a, has_b }));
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
        let ours = std::path::PathBuf::from(concat!(env!("CARGO_MANIFEST_DIR"), "/../analysis/ps4-0133/worlds/bundles.tsv"));
        let (dir, bundles) = match std::env::var_os("D1B_WORLD_TABLES") {
            Some(d) => (std::path::PathBuf::from(&d), std::path::PathBuf::from(d).join("bundles.tsv")),
            None => match beside_exe.filter(|d| d.join("activities.tsv").is_file()) {
                Some(d) => (d.clone(), d.join("bundles.tsv")),
                None => (repo, ours),
            },
        };
        match WorldTables::load(&dir, &bundles) {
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
pub(crate) mod tests {
    use super::*;

    /// Reads a frame the way 0x2A1C40/0x2D0CD0 do, for the kinds written here.
    fn decode(frame: &[u8]) -> (u8, u32, bool, Vec<(RowKey, Value)>) {
        let mut r = BitReader::new(frame);
        let gen = r.bits(8) as u8;
        if r.bit() {
            // authority block: 65 changed bits, present bit, the table
            r.bits(AUTHORITY_BLOCKS as u32);
            assert!(r.bit());
            invest::decode(&mut r, TYPE_AUTHORITY);
        }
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
            let a = if r.bit() { invest::decode(&mut r, a_tag(k.kind).unwrap()) } else { Value::Struct(Vec::new()) };
            let used = before - r.remaining_bits();
            if used < len && b_tag(k.kind).is_some() {
                r.bits((len - used) as u32); // the B part
            }
            assert_eq!(before - r.remaining_bits(), len, "entry length");
            out.push((k, a));
        }
        assert!(!r.overrun);
        (gen, stamp, init, out)
    }

    const LIFE: RowKey = RowKey { group: 0x4786c0e0, kind: kind::LIFETIME, index: 3 };
    fn a_only(key: RowKey) -> Declared {
        Declared { key, has_a: true, has_b: false }
    }

    #[test]
    fn heartbeat_is_six_bytes() {
        assert_eq!(encode_frame(0, None, 45, false, std::iter::empty()).len(), 6);
    }

    #[test]
    fn what_a_script_sets_is_in_the_frame() {
        use crate::objectives::{Objective, Progress, Waypoint, NAV_POINT};
        let row = |kind, index| RowKey { group: 0x992b_b471, kind, index };
        let nav = row(NAV_POINT, 87);
        let shown = Objective { stage: 2, waypoint: Some(Waypoint { target: nav, nav: Some(nav) }), progress: Some(Progress { current: 1, total: 3 }), ..Default::default() };
        let mut played = SequenceState::default();
        played.play(7);
        let values = [
            (row(kind::PLAYER_OBJECTIVE, 3), shown.value()),
            (row(kind::SEQUENCE, 4), played.value()),
            (row(kind::TRIGGER_GROUP, 9), trigger_group_value(row(58, 1), true)),
            (row(kind::LOOT, 16), loot_value(true, 2)),
        ];
        let mut t = RowTable::new(0, &values.clone().map(|(k, _)| a_only(k)), LIFE.group);
        assert!(t.held().is_empty());
        for (k, v) in &values {
            assert!(t.set_value(*k, v.clone()));
        }
        let (_, _, _, e) = decode(&t.tick(Instant::now()).unwrap());
        let as_sent = |k: RowKey, v: &Value| {
            let ty = a_tag(k.kind).unwrap();
            Value::Struct(sent(ty, v))
        };
        for (k, v) in &values {
            let got = &e.iter().find(|(g, _)| g == k).unwrap().1;
            assert_eq!(*got, as_sent(*k, v), "{k:?}");
            assert_ne!(*got, Value::Struct(Vec::new()), "{k:?} went out as the client's default");
        }
        // a kind nothing is known of is not said to be sent
        assert!(!t.set_value(row(8, 1), Value::Struct(Vec::new())));
    }

    #[test]
    fn an_activity_has_its_own_lifetime() {
        let t = world_tables().expect("world tables");
        // the patrols of the Cosmodrome, Mars, the Moon and Venus, and the Tower
        for index in [93, 95, 96, 97, 1] {
            let (world, start, group) = t.activity(index).unwrap();
            for set in [start, 0] {
                let rows = t.rows(world, set, group);
                if rows.is_empty() {
                    continue;  // (the Moon has no set 0)
                }
                let table = RowTable::new(0, &rows, group);
                assert_eq!(table.lifetime_row.map(|k| k.group), Some(group), "{world} {set}");
            }
        }
    }

    #[test]
    fn full_list_then_deltas() {
        // a row of a kind without a layout here goes out with the client's default
        let cine = RowKey { group: 0x992bb471, kind: 8, index: 1 };
        let declared = [a_only(LIFE), a_only(cine)];
        let mut t = RowTable::new(0, &declared, LIFE.group);
        assert_eq!(t.held(), &[cine]);
        t.set_lifetime(lifetime::PREGAME);
        let t0 = Instant::now();
        let (gen, stamp, init, e) = decode(&t.tick(t0).unwrap());
        assert_eq!((gen, stamp, init), (0, 0, true));
        // every declared row: the held one with its default (image absent)
        assert_eq!(e.len(), 2);
        assert_eq!(e[1], (cine, Value::Struct(Vec::new())));
        assert_eq!(e[0].0, LIFE);
        let Value::Struct(f) = &e[0].1 else { panic!() };
        assert_eq!(f[0].as_ref().unwrap().int(), lifetime::PREGAME);
        // not in the world yet: the full list again after a second, not before
        assert!(t.tick(t0 + Duration::from_millis(500)).is_none());
        let (_, stamp, init, _) = decode(&t.tick(t0 + Duration::from_millis(1000)).unwrap());
        assert_eq!((stamp, init), (10, true));
        // first sense: the rows are bound now; one more full list, then heartbeats after 3 s
        assert!(!t.on_sense(&[0b1000_0000, 0b0000_0000]));
        let (_, _, init, e) = decode(&t.tick(t0 + Duration::from_millis(1100)).unwrap());
        assert!(init && e.len() == 2);
        assert!(t.tick(t0 + Duration::from_millis(1200)).is_none());
        let (_, _, init, e) = decode(&t.tick(t0 + Duration::from_millis(4100)).unwrap());
        assert!(!init && e.is_empty());
        // a change goes out at the next tick as a delta
        t.set_lifetime(lifetime::ACTIVE);
        let (_, stamp, init, e) = decode(&t.tick(t0 + Duration::from_millis(4200)).unwrap());
        assert_eq!((stamp, init, e.len()), (42, false, 1));
        let Value::Struct(f) = &e[0].1 else { panic!() };
        assert_eq!(f[0].as_ref().unwrap().int(), lifetime::ACTIVE);
    }

    #[test]
    fn ready_on_a_later_sense_with_entries() {
        let mut t = RowTable::new(3, &[a_only(LIFE)], LIFE.group);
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
    fn a_sense_from_another_group_renames_nothing() {
        // the patrols: the activity bundle is 0x0EC11855, the client's first sense names a
        // player row of the global group. Renaming the activity's rows onto the global group
        // sent images to client rows of other types (a crash in 0x101EB30).
        let act = RowKey { group: 0x0ec1_1855, kind: kind::LIFETIME, index: 180 };
        let mut t = RowTable::new(0, &[a_only(act), a_only(LIFE)], act.group);
        t.set_lifetime(lifetime::PREGAME);
        let t0 = Instant::now();
        t.tick(t0).unwrap();
        let mut w = BitWriter::default();
        w.bit(true);
        w.bits(0, 8);
        w.bit(false);
        w.bit(true);
        invest::encode(&mut w, TYPE_NAME, &name_value(RowKey { group: GLOBAL_GROUP, kind: PLAYER_ROW_KIND, index: 5 }));
        t.on_sense(&w.finish());
        let (_, _, _, e) = decode(&t.tick(t0 + Duration::from_millis(100)).unwrap());
        let keys: Vec<RowKey> = e.iter().map(|x| x.0).collect();
        assert_eq!(keys, vec![act, LIFE]);
    }

    #[test]
    fn the_player_bundle_falls_back_to_the_global_group() {
        let own = RowKey { group: 0x0ec1_1855, kind: kind::LIFETIME, index: 180 };
        let global = |i| Declared { key: RowKey { group: GLOBAL_GROUP, kind: kind::PLAYER_BUNDLE, index: i }, has_a: true, has_b: true };
        let mut t = RowTable::new(0, &[a_only(own), global(6), global(5)], own.group);
        assert!(t.set_player(0x4d31_0000_0000_0100));
        assert!(t.rows[&RowKey { group: GLOBAL_GROUP, kind: kind::PLAYER_BUNDLE, index: 5 }].a.is_some());
        assert!(t.rows[&RowKey { group: GLOBAL_GROUP, kind: kind::PLAYER_BUNDLE, index: 6 }].a.is_none());
        let mut t = RowTable::new(0, &[a_only(own)], own.group);
        assert!(!t.set_player(1));
    }

    #[test]
    fn rows_declared_in_the_world_go_out_in_full_lists() {
        let mut t = RowTable::new(0, &[a_only(LIFE)], LIFE.group);
        let t0 = Instant::now();
        t.tick(t0).unwrap();
        // the client's first sense: in the world, one more full list, then deltas
        let mut w = BitWriter::default();
        w.bit(true);
        w.bits(0, 8);
        w.bit(false);
        w.bit(false);
        t.on_sense(&w.finish());
        let (_, _, init, _) = decode(&t.tick(t0 + Duration::from_millis(100)).unwrap());
        assert!(init);
        assert!(t.tick(t0 + Duration::from_millis(200)).is_none());
        // a slice set loads: its rows are named in full lists for a while, then deltas again
        let more = RowKey { group: 0x992bb471, kind: 5, index: 8 };
        assert_eq!(t.declare(&[a_only(LIFE), a_only(more)], t0 + Duration::from_secs(1)), 1);
        let (_, _, init, e) = decode(&t.tick(t0 + Duration::from_millis(1300)).unwrap());
        assert!(init);
        assert_eq!(e.len(), 2);
        let (_, _, init, _) = decode(&t.tick(t0 + Duration::from_millis(2400)).unwrap());
        assert!(init, "still in the window");
        assert!(t.tick(t0 + Duration::from_millis(2500)).is_none(), "once a second");
        let late = t0 + Duration::from_secs(1) + DECLARE_WINDOW + Duration::from_secs(1);
        let (_, _, init, e) = decode(&t.tick(late).unwrap());
        assert!(!init && e.is_empty(), "heartbeat after the window");
    }

    /// Until a slice set's group is sensed its rows are repeated, but not those the client has: a squad's row
    /// applied again would have the client choose the squad's place in its task again.
    #[test]
    fn rows_the_client_has_are_not_repeated_while_a_slice_set_loads() {
        let squad = |group, index| RowKey { group, kind: kind::SQUAD, index };
        let both = |key| Declared { key, has_a: true, has_b: true };
        let (here, there, more) = (squad(0x062D_D95D, 7), squad(0x9243_DFFB, 14), RowKey { group: LIFE.group, kind: 5, index: 8 });
        let sense = |initial: bool, row: Option<RowKey>| {
            let mut w = BitWriter::default();
            w.bit(initial);
            w.bits(0, 8);
            w.bit(false);
            if let Some(k) = row {
                w.bit(true);
                invest::encode(&mut w, TYPE_NAME, &name_value(k));
                w.bit(false);
                w.bits(1, 32);
            }
            w.bit(false);
            w.finish()
        };
        let mut t = RowTable::new(0, &[a_only(LIFE), both(here)], LIFE.group);
        let t0 = Instant::now();
        let at = |ms| t0 + Duration::from_millis(ms);
        t.tick(t0).unwrap();
        t.on_sense(&sense(true, None));
        t.tick(at(100)).unwrap();
        t.on_sense(&sense(false, Some(here)));
        assert_eq!(t.declare(&[both(here), both(there), a_only(more)], at(1000)), 2);
        let names = |f: Vec<u8>| decode(&f).3.into_iter().map(|e| e.0).collect::<Vec<_>>();
        assert_eq!(names(t.tick(at(1200)).unwrap()).len(), 4, "everything in the window");
        let late = 1000 + DECLARE_WINDOW.as_millis() as u64;
        assert_eq!(names(t.tick(at(late)).unwrap()), [more, there], "then only the new rows");
        assert!(t.tick(at(late + 500)).is_none(), "once a second");
        // a change to a row the client has still goes out, once
        t.set_value(here, crate::squads::Squad { generation: 1, ..Default::default() }.value(3));
        assert_eq!(names(t.tick(at(late + 600)).unwrap()), [here]);
        assert_eq!(names(t.tick(at(late + 1700)).unwrap()).len(), 2);
        // the new group is sensed: its rows are bound, nothing more to repeat
        t.on_sense(&sense(false, Some(there)));
        let (_, _, init, e) = decode(&t.tick(at(late + 5000)).unwrap());
        assert!(!init && e.is_empty(), "a heartbeat");
        // the next slice set brings a row of a group sensed before: it is repeated until it is sensed itself
        let next = squad(there.group, 15);
        assert_eq!(t.declare(&[both(next)], at(late + 6000)), 1);
        let later = late + 7000 + DECLARE_WINDOW.as_millis() as u64;
        t.on_sense(&sense(false, Some(there)));
        assert_eq!(names(t.tick(at(later)).unwrap()), [next]);
        t.on_sense(&sense(false, Some(next)));
        assert!(names(t.tick(at(later + 5000)).unwrap()).is_empty());
        // and so are the rows of a slice set the client loads again
        t.await_binding(&[next], at(later + 6000));
        assert_eq!(names(t.tick(at(later + 7000 + DECLARE_WINDOW.as_millis() as u64)).unwrap()), [next]);
    }

    #[test]
    fn a_value_set_early_waits_for_its_row() {
        let squad = RowKey { group: 0xFC0E_45A3, kind: kind::SQUAD, index: 21 };
        let mut t = RowTable::new(0, &[a_only(LIFE)], LIFE.group);
        let v = crate::squads::Squad { generation: 1, ..Default::default() }.value(1);
        assert!(!t.set_value(squad, v.clone()));
        assert!(!t.knows(&squad));
        let other = RowKey { index: 22, ..squad };
        t.declare(&[squad, other].map(|key| Declared { key, has_a: true, has_b: true }), Instant::now());
        assert_eq!(t.rows[&squad].a, Some(v));
        assert_eq!(t.unset(kind::SQUAD, &[squad.group].into()), [other]);
        assert!(t.unset(kind::SQUAD, &[1].into()).is_empty());
    }

    /// A value's fields as the client decodes them from the wire.
    fn sent(ty: &str, v: &Value) -> Vec<Option<Value>> {
        let mut w = BitWriter::default();
        invest::encode(&mut w, ty, v);
        let data = w.finish();
        let Value::Struct(f) = invest::decode(&mut BitReader::new(&data), ty) else { panic!() };
        f
    }

    #[test]
    fn a_sequence_plays_switches_and_stops() {
        let step = |s: &SequenceState| sent(SEQUENCE_TYPE, &s.value())[1].as_ref().unwrap().int() & 0xFF;
        let start = |s: &SequenceState| sent(SEQUENCE_TYPE, &s.value())[0].as_ref().unwrap().int();
        let switches = |s: &SequenceState| format!("{:?}", sent(SEQUENCE_TYPE, &s.value())[2]);
        let mut s = SequenceState::default();
        assert_eq!(step(&s), 0xFF, "never played");
        s.play(500);
        assert_eq!((start(&s), step(&s)), (500, 1));
        let none = switches(&s);
        // a switch while it plays is no new start
        s.switch = Some(7);
        assert_eq!((start(&s), step(&s)), (500, 1));
        let seven = switches(&s);
        assert!(seven != none && seven.contains("Int(1)") && seven.contains("Int(7)"), "{seven}");
        s.stop();
        assert_eq!((step(&s), switches(&s)), (0xFF, none));
        // and the next start is a step the client has not seen
        s.play(900);
        assert_eq!((start(&s), step(&s)), (900, 2));
        s.step = 0xFE;
        s.play(901);
        assert_eq!(step(&s), 1);
    }

    #[test]
    fn a_device_goes_by_its_first_channel() {
        let ch = |v: f32, stamp, snap| [Some(Value::Float(v)), Some(Value::Int(stamp)), Some(Value::Bool(snap))];
        assert_eq!(device_value(0.5, 2, true), Value::Struct([ch(0.5, 2, true), ch(0.0, 0, false), ch(0.0, 0, false)].concat()));
    }

    #[test]
    fn a_trigger_group_names_its_volume() {
        let volume = RowKey { group: 0xDAFF_45EA, kind: 58, index: 136 };
        for on in [true, false] {
            let f = sent(TRIGGER_GROUP_TYPE, &trigger_group_value(volume, on));
            let Some(Value::Struct(r)) = &f[0] else { panic!("{f:?}") };
            assert_eq!(r.iter().map(|v| v.as_ref().unwrap().int() & 0xFFFF_FFFF).collect::<Vec<_>>(), [0xDAFF_45EA, 58, 136]);
            assert_eq!(f[1].as_ref().unwrap().int(), i64::from(on));
        }
    }

    #[test]
    fn a_lifetime_image_reads_as_the_lifetime_value() {
        // the live idle image as bytes (D1 Reimagined's audited image, offsets of 0x808008A3)
        let mut b = vec![0u8; 0x4E8];
        b[0] = 3;
        b[1] = 0xFF;
        b[2] = 1;
        b[4..8].copy_from_slice(&(-1i32).to_le_bytes());
        b[8..12].copy_from_slice(&0x811c_9dc5u32.to_le_bytes());
        b[0xC..0x10].copy_from_slice(&(-1i32).to_le_bytes());
        b[0x4C8..0x4CC].copy_from_slice(&(-1i32).to_le_bytes());
        b[0x4CC..0x4D0].copy_from_slice(&0x811c_9dc5u32.to_le_bytes());
        b[0x4D8..0x4DC].copy_from_slice(&(-1i32).to_le_bytes());
        b[0x4DC..0x4E0].copy_from_slice(&0x811c_9dc5u32.to_le_bytes());
        b[0x4E0..0x4E4].copy_from_slice(&[0xFF, 0x00, 0xFF, 0xFF]);
        b[0x4E4..0x4E8].copy_from_slice(&0x811c_9dc5u32.to_le_bytes());
        let enc = |v: &Value| {
            let mut w = BitWriter::default();
            invest::encode(&mut w, "0x808008a3", v);
            w.finish()
        };
        let from = invest::from_image("0x808008a3", &b);
        let mut ours = lifetime_value(3, LifetimeNotes::default());
        // ours leaves the optional members after +0x4E4 (and the block at +0x10) absent; the
        // image has them all present with zero values, so compare the decoded fields instead
        let Value::Struct(f) = &from else { panic!() };
        let Value::Struct(o) = &mut ours else { panic!() };
        for i in [0usize, 1, 2, 3, 4, 5, 8, 9, 12, 14] {
            assert_eq!(f[i].as_ref().map(|v| v.int() as u32), o[i].as_ref().map(|v| v.int() as u32), "member {i}");
        }
        // a darkness zone's rule, the phase and the point to come back at, as the wire has them
        let dark = lifetime_value(3, LifetimeNotes { phase: Some((5, 0x85F2_C86D, 4)), respawn: Some((32, 0x10BE_84B5)), dark: true });
        let bytes = enc(&dark);
        let Value::Struct(d) = invest::decode(&mut BitReader::new(&bytes), "0x808008a3") else { panic!() };
        assert_eq!([3, 4, 5, 8, 9].map(|i: usize| d[i].as_ref().map(|v| v.int() as u32)), [5, 0x85F2_C86D, 4, 32, 0x10BE_84B5].map(Some));
        assert_eq!(invest::show(d[6].as_ref().unwrap()), invest::show(match &dark { Value::Struct(f) => f[6].as_ref().unwrap(), _ => panic!() }));
        let name = |v: &Option<Value>| match v {
            Some(Value::Struct(n)) => n.iter().map(|x| x.as_ref().map_or(0, |v| v.int() as u32)).collect::<Vec<_>>(),
            _ => Vec::new(),
        };
        assert_eq!(name(&f[13]), name(&o[13]));
        assert!(!enc(&from).is_empty());
    }

    #[test]
    fn the_sensed_team_goes_into_the_player_bundle() {
        let player = RowKey { group: 0x40aebf90, kind: kind::PLAYER_BUNDLE, index: 4 };
        let mut t = RowTable::new(0, &[a_only(LIFE), Declared { key: player, has_a: true, has_b: true }], player.group);
        assert!(t.set_player(0x2000_0000_070e_7cf3));
        let team = |t: &RowTable| match &t.rows[&player].a {
            Some(Value::Struct(f)) => match &f[1] {
                Some(Value::Struct(g)) => g[2].as_ref().map(Value::int),
                _ => None,
            },
            _ => None,
        };
        assert_eq!(team(&t), Some(-1));
        // a sense frame: the player row's B with team 0, then a row of an unknown B type
        let b = Value::Struct(vec![None, Some(Value::Struct(vec![None, None, Some(Value::Int(0))])), None]);
        let mut w = BitWriter::default();
        w.bit(false);
        w.bits(0, 8);
        w.bit(false);
        w.bit(true);
        invest::encode(&mut w, TYPE_NAME, &name_value(player));
        w.bit(true);
        invest::encode(&mut w, "0x80802c30", &b);
        w.bits(7, 32);
        w.bit(true);
        invest::encode(&mut w, TYPE_NAME, &name_value(RowKey { group: 1, kind: 99, index: 0 }));
        w.bits(0, 13);
        let data = w.finish();
        let s = parse_sense(&data).unwrap();
        assert_eq!(s.entries.len(), 1);
        t.take_player_sense(&data);
        assert_eq!(team(&t), Some(0));
    }

    /// The client's own word that its Guardian can spawn makes it ready, in whichever sense it comes: a fast client's
    /// first sense has it already and no other follows (B0365: a black screen for good).
    #[test]
    fn the_player_is_ready_when_the_client_says_so() {
        let player = RowKey { group: LIFE.group, kind: kind::PLAYER_BUNDLE, index: 5 };
        let sense = |initial: bool, can_spawn: bool| {
            let head = [Value::Int(14), Value::Int(1), Value::Bool(true), Value::Bool(can_spawn), Value::Bool(false), Value::Int(2), Value::Int(1)];
            let b = Value::Struct(vec![Some(Value::Struct(head.into_iter().map(Some).collect()))]);
            let mut w = BitWriter::default();
            w.bit(initial);
            w.bits(0, 8);
            w.bit(false);
            w.bit(true);
            invest::encode(&mut w, TYPE_NAME, &name_value(player));
            w.bit(true);
            invest::encode(&mut w, "0x80802c30", &b);
            w.bits(1, 32);
            w.bit(false);
            w.finish()
        };
        let table = || {
            let mut t = RowTable::new(0, &[a_only(LIFE), Declared { key: player, has_a: true, has_b: true }], LIFE.group);
            assert!(t.set_player(0x4d31_0000_0000_0100));
            t
        };
        let mut slow = table();
        assert!(!slow.on_sense(&sense(true, false)));
        assert!(!slow.on_sense(&sense(false, false)), "a change of something else");
        assert!(slow.on_sense(&sense(false, true)));
        assert!(!slow.on_sense(&sense(false, true)), "once");
        assert!(table().on_sense(&sense(true, true)), "a fast client's only sense");
    }

    #[test]
    fn a_moved_device_carries_its_command() {
        let v = object_value(&ObjectState { incarnation: 1, present: true, device: Some(Device { moves: 1, snaps: 0, position: 1.0, ..Default::default() }), enabled: None, carryable: false, ..Default::default() });
        let mut w = BitWriter::default();
        invest::encode(&mut w, OBJECT_TYPE, &v);
        let bytes = w.finish();
        let mut r = invest::BitReader::new(&bytes);
        let back = invest::decode(&mut r, OBJECT_TYPE);
        let Value::Struct(f) = back else { panic!() };
        assert_eq!(f[0].as_ref().unwrap().int(), 1);
        assert_eq!(f[1].as_ref().unwrap().int(), 1);
        assert_eq!(f[2].as_ref().unwrap().int(), 1);
        // the command list: one typed value, decoded as its type's members
        let Some(Value::Struct(list)) = &f[4] else { panic!("{:?}", f[4]) };
        assert_eq!(list[0].as_ref().unwrap().int(), 1);
        let Some(Value::Array(cmds)) = &list[1] else { panic!() };
        let Some(Value::Struct(typed)) = &cmds[0] else { panic!("{:?}", cmds[0]) };
        assert_eq!(typed[0], Some(Value::Int(DEVICE_COMMAND_TYPE as i64)));
        let Some(Value::Struct(ch)) = &typed[1] else { panic!("{:?}", typed[1]) };
        // as the live host armed a tripmine: only the position's channel moves, and nothing snaps
        let sent: Vec<(i64, i64, &Option<Value>)> = ch.chunks(3).map(|c| (c[0].as_ref().unwrap().int(), c[1].as_ref().unwrap().int(), &c[2])).collect();
        let f = |v| Some(Value::Float(v));
        assert_eq!(sent, [(0, 0, &f(1.0)), (0, 0, &f(0.0)), (1, 0, &f(1.0))]);
        // a created object with no device: an empty command list, and nothing left over
        let v = object_value(&ObjectState { incarnation: 1, present: true, device: None, enabled: None, carryable: false, ..Default::default() });
        let mut w = BitWriter::default();
        invest::encode(&mut w, OBJECT_TYPE, &v);
        let n = w.finish().len();
        assert!(n < bytes.len());
    }

    /// An object's commands as the client reads them back: (type, value).
    fn commands(o: &ObjectState) -> Vec<(i64, Value)> {
        let mut w = BitWriter::default();
        invest::encode(&mut w, OBJECT_TYPE, &object_value(o));
        let bytes = w.finish();
        let mut r = BitReader::new(&bytes);
        let Value::Struct(f) = invest::decode(&mut r, OBJECT_TYPE) else { panic!() };
        assert!(!r.overrun);
        let Some(Value::Struct(list)) = &f[4] else { panic!("{:?}", f[4]) };
        let Some(Value::Array(items)) = &list[1] else { panic!() };
        items
            .iter()
            .flatten()
            .map(|i| match i {
                Value::Struct(t) => (t[0].as_ref().unwrap().int(), t[1].clone().unwrap()),
                v => panic!("{v:?}"),
            })
            .collect()
    }

    #[test]
    fn a_beacon_shows_the_kind_of_its_mission() {
        let marker = Some(Marker { shown: true, kind: 18, number: 4 });
        let c = commands(&ObjectState { incarnation: 1, present: true, enabled: Some(true), arming: 3, marker, ..Default::default() });
        assert_eq!(c.iter().map(|c| c.0).collect::<Vec<_>>(), [INTERACTABLE_COMMAND_TYPE as i64, MARKER_COMMAND_TYPE as i64]);
        let (Value::Struct(usable), Value::Struct(m)) = (&c[0].1, &c[1].1) else { panic!() };
        assert_eq!(usable[2], Some(Value::Int(3)), "another arming is another use");
        assert_eq!((&m[0], &m[2], &m[4]), (&Some(Value::Bool(true)), &Some(Value::Int(18)), &Some(Value::Int(4))));
        // a light bridge's piece without power
        let c = commands(&ObjectState { device: Some(Device { powered: 1, power: 0.0, ..Default::default() }), ..Default::default() });
        let Value::Struct(ch) = &c[0].1 else { panic!() };
        assert_eq!((&ch[0], &ch[2], &ch[6]), (&Some(Value::Int(1)), &Some(Value::Float(0.0)), &Some(Value::Int(0))));
    }

    #[test]
    fn an_enabled_object_is_for_everyone() {
        let on = ObjectState { incarnation: 1, present: true, device: None, enabled: Some(true), carryable: false, ..Default::default() };
        let c = commands(&on);
        // mode 2 (not closed), no player filter, the latch at rest
        let none = Value::Struct(vec![Some(Value::Int(NONE_HASH as u32 as i32 as i64)), Some(Value::Int(-1)), Some(Value::Int(-1))]);
        let want = Value::Struct(vec![Some(Value::Int(2)), Some(none), Some(Value::Int(0)), Some(Value::Bool(false))]);
        assert_eq!(c, [(INTERACTABLE_COMMAND_TYPE as i64, want)]);
        // with a device both commands go, and an object nobody enabled carries none
        let carried = commands(&ObjectState { carryable: true, enabled: None, ..on });
        assert_eq!((carried.len(), carried[0].0), (1, CARRY_COMMAND_TYPE as i64));
        let types: Vec<i64> = commands(&ObjectState { device: Some(Device { moves: 1, snaps: 0, position: 1.0, ..Default::default() }), ..on }).iter().map(|c| c.0).collect();
        assert_eq!(types, [INTERACTABLE_COMMAND_TYPE as i64, DEVICE_COMMAND_TYPE as i64]);
        assert!(commands(&ObjectState { enabled: None, ..on }).is_empty());
        // closed: mode 1, the rest the same
        let shut = commands(&ObjectState { enabled: Some(false), ..on });
        let (Value::Struct(open), Value::Struct(shut)) = (&c[0].1, &shut[0].1) else { panic!() };
        assert_eq!((&shut[0], &shut[1..]), (&Some(Value::Int(1)), &open[1..]));
    }

    /// A message 6 with these rows' images.
    pub(crate) fn sense_of(rows: &[(RowKey, Value)]) -> Vec<u8> {
        let mut w = BitWriter::default();
        w.bit(false);
        w.bits(0, 8);
        w.bit(false);
        for (k, v) in rows {
            w.bit(true);
            invest::encode(&mut w, TYPE_NAME, &name_value(*k));
            w.bit(true);
            invest::encode(&mut w, b_tag(k.kind).unwrap(), v);
            w.bits(1, 32);
        }
        w.bit(false);
        w.finish()
    }

    /// An object's sense with these components: (type, members).
    pub(crate) fn object_sense(components: &[(i64, Vec<Option<Value>>)]) -> Value {
        let int = |v: i64| Some(Value::Int(v));
        let items = components.iter().map(|(ty, f)| Some(Value::Struct(vec![int(*ty), Some(Value::Struct(f.clone()))]))).collect();
        let list = Value::Struct(vec![int(components.len() as i64), Some(Value::Array(items))]);
        Value::Struct(vec![int(1), Some(Value::Bool(true)), int(0), Some(Value::Struct(vec![int(0), int(0)])), Some(list)])
    }

    #[test]
    fn a_used_object_and_a_monitor_are_read() {
        let int = |v: i64| Some(Value::Int(v));
        let object = RowKey { group: 0x41D6_1614, kind: kind::OBJECT, index: 46 };
        let monitor = RowKey { group: 0x41D6_1614, kind: kind::PLAYER_MONITOR, index: 58 };
        let latch = |used| (INTERACTABLE_SENSE_TYPE, vec![Some(Value::Bool(used)), int(0)]);
        let device = (DEVICE_COMMAND_TYPE as i64, vec![int(1), int(1), Some(Value::Float(1.0)), int(1), int(1), Some(Value::Float(1.0)), int(1), int(1), Some(Value::Float(1.0))]);
        let inside = Value::Struct(vec![Some(Value::Bool(true)), Some(Value::Bool(false)), int(2), int(0)]);
        let data = sense_of(&[(object, object_sense(&[device.clone(), latch(true)])), (monitor, inside)]);
        let s = parse_sense(&data).unwrap().entries;
        assert_eq!((s[0].0, s[1].0), (object, monitor));
        assert!(object_used(s[0].1.as_ref().unwrap()));
        assert_eq!(monitor_sense(s[1].1.as_ref().unwrap()), Some((true, 2)));
        // not used yet; a device alone
        assert!(!object_used(&object_sense(&[device.clone(), latch(false)])));
        assert!(!object_used(&object_sense(&[device])));
    }

    #[test]
    fn lengths_and_identifiers_from_the_packages() {
        let seq = |index| sequence_length(RowKey { group: 0x0DE8_0B0D, kind: kind::SEQUENCE, index });
        // the Ghost's first line in Restoration (5.96 s in D1 Reimagined's export too); music without an end
        assert_eq!(seq(3), Some(Some(5.96)));
        assert_eq!(seq(1), Some(Some(0.0)));
        assert_eq!(seq(999), None);
        // an objective's incoming sequence with nothing in it (A Guardian Rises, obj_m0_phase00_m1)
        let empty = host_tables().sequences.iter().filter(|(k, v)| k.group == 0x992B_B471 && v.is_none()).count();
        assert!(empty > 5, "{empty}");
        assert_eq!(identified(0x67FB_6149), [RowKey { group: 0x7029_BD3D, kind: kind::OBJECT, index: 38 }]);
        assert!(identified(0x1234).is_empty());
        // that one is not sensed but named; Fallen S.A.B.E.R.'s pod door is neither
        assert!(use_is_reported(RowKey { group: 0x7029_BD3D, kind: kind::OBJECT, index: 38 }));
        assert!(!use_is_reported(RowKey { group: 0x3E36_929D, kind: kind::OBJECT, index: 0 }));
    }

    #[test]
    fn squad_senses_are_read() {
        let squad = RowKey { group: 0xFC0E_45A3, kind: kind::SQUAD, index: 7 };
        let mut fields: Vec<Option<Value>> = vec![None; 10];
        fields[3] = Some(Value::Int(3));
        fields[6] = Some(Value::Int(0));
        fields[7] = Some(Value::Bool(false));
        fields[8] = Some(Value::Bool(false));
        let mut w = BitWriter::default();
        w.bit(false);
        w.bits(0, 8);
        w.bit(false);
        w.bit(true);
        invest::encode(&mut w, TYPE_NAME, &name_value(squad));
        w.bit(true);
        invest::encode(&mut w, "0x80800357", &Value::Struct(fields));
        w.bits(1, 32);
        w.bit(false);
        let data = w.finish();
        assert_eq!(squad_senses(&data), vec![(squad, crate::squads::Sense { generation: None, in_area: Some(3), dead: None })]);
    }

    /// A client that comes into a new world (back from a film's slice set) has lost its authority, and takes a grant
    /// only when its number is new: without one it made no more objects.
    #[test]
    fn a_new_world_is_granted_anew() {
        let mut t = RowTable::new(0, &[a_only(LIFE)], LIFE.group);
        t.grant(Value::Array((1..=8).map(|b| Some(Value::Int(b))).collect()), 22);
        let seq = |f: &[u8]| {
            let mut r = BitReader::new(f);
            r.bits(8);
            assert!(r.bit(), "authority block");
            r.bits(AUTHORITY_BLOCKS as u32);
            r.bit();
            let Value::Struct(f) = invest::decode(&mut r, TYPE_AUTHORITY) else { panic!() };
            let Some(Value::Array(blocks)) = &f[1] else { panic!() };
            let Some(Value::Struct(b)) = &blocks[0] else { panic!() };
            b[1].as_ref().unwrap().int()
        };
        let arrives = {
            let mut w = BitWriter::default();
            w.bit(true);
            w.bits(0, 8);
            w.bits(0, 2);
            w.finish()
        };
        let t0 = Instant::now();
        assert_eq!(seq(&t.tick(t0).unwrap()), 1);
        t.on_sense(&arrives);
        assert_eq!(seq(&t.tick(t0 + Duration::from_secs(2)).unwrap()), 1, "the first world");
        t.on_sense(&arrives);
        assert_eq!(seq(&t.tick(t0 + Duration::from_secs(4)).unwrap()), 2);
    }

    #[test]
    fn full_lists_carry_the_join_grant() {
        let mut t = RowTable::new(0, &[a_only(LIFE)], LIFE.group);
        let machine = Value::Array((1..=8).map(|b| Some(Value::Int(b))).collect());
        t.grant(machine.clone(), 22);
        let f = t.tick(Instant::now()).unwrap();
        let mut r = BitReader::new(&f);
        r.bits(8);
        assert!(r.bit(), "authority block");
        let changed = r.bits(AUTHORITY_BLOCKS as u32);
        // block 0 is the first bit: blocks 0..22 and 64
        assert_eq!(changed, ((1u64 << 22) - 1) << (65 - 22) | 1);
        assert!(r.bit());
        let Value::Struct(f) = invest::decode(&mut r, TYPE_AUTHORITY) else { panic!() };
        let Some(Value::Array(blocks)) = &f[1] else { panic!() };
        let Some(Value::Struct(b0)) = &blocks[0] else { panic!() };
        assert_eq!(b0[0].as_ref(), Some(&machine));
        assert_eq!(b0[1].as_ref().map(Value::int), Some(1));
        let Some(Value::Struct(b30)) = &blocks[30] else { panic!() };
        assert!(b30[0].is_none());
    }

    #[test]
    fn a_monitor_goes_out_without_a_player_filter() {
        assert_eq!(a_tag(kind::PLAYER_MONITOR), Some("0x808006eb"));
        let Some(Value::Struct(f)) = idle_value(kind::PLAYER_MONITOR) else { panic!() };
        let Some(Value::Struct(filter)) = &f[0] else { panic!() };
        assert_eq!(filter[1..], [Some(Value::Int(-1)), Some(Value::Int(-1))]);
    }

    #[test]
    fn idle_values_match_the_live_images() {
        // 0x8080254D as the live host sent it: 00000000 02000000 0000 0000 c59d1c81 ff 00 ffff ff ...
        for (kind, ty, bits) in [(kind::CINEMATIC, "0x8080254d", None), (kind::PLAYER_TRIGGER, "0x80800463", Some(33))] {
            let v = idle_value(kind).unwrap();
            let mut w = BitWriter::default();
            invest::encode(&mut w, ty, &v);
            if let Some(n) = bits {
                assert_eq!(w.bit_len(), n);
            }
            let data = w.finish();
            let Value::Struct(f) = invest::decode(&mut BitReader::new(&data), ty) else { panic!() };
            match kind {
                kind::CINEMATIC => {
                    assert_eq!(f[1].as_ref().map(Value::int), Some(2));
                    let Some(Value::Struct(name)) = &f[4] else { panic!() };
                    assert_eq!(name[0].as_ref().map(|v| v.int() as u32 as i64), Some(NONE_HASH));
                    assert_eq!(name[1].as_ref().map(Value::int), Some(-1));
                    assert_eq!(name[2].as_ref().map(Value::int), Some(-1));
                    assert_eq!(f[5].as_ref().map(Value::int), Some(-1));
                }
                _ => assert_eq!(f[0].as_ref().map(Value::int), Some(1)),
            }
        }
    }

    #[test]
    fn player_bundle_round_trips() {
        let v = player_bundle(0x4D30_0000_0000_0201);
        let mut w = BitWriter::default();
        invest::encode(&mut w, "0x808022a5", &v);
        
        let data = w.finish();
        let mut r = BitReader::new(&data);
        let Value::Struct(f) = invest::decode(&mut r, "0x808022a5") else { panic!() };
        let Some(Value::Struct(head)) = &f[0] else { panic!() };
        assert_eq!(head[0].as_ref().map(Value::int), Some(-1));
        assert_eq!(head[1].as_ref().map(|v| v.int() as u32 as i64), Some(NONE_HASH));
        assert_eq!(head[3].as_ref().map(Value::int), Some(1));
        let Some(Value::Struct(id)) = &f[2] else { panic!() };
        // memory order at +0x40: 4D 30 00 00 00 00 02 01 (the id's bytes reversed)
        assert_eq!((id[0].as_ref().unwrap().int() as u64).to_le_bytes(), [0x4D, 0x30, 0, 0, 0, 0, 0x02, 0x01]);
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
        let keys: Vec<RowKey> = rows.iter().map(|d| d.key).collect();
        assert_eq!(keys, theirs);
        assert!(rows.contains(&Declared { key: RowKey { group, kind: kind::LIFETIME, index: 3 }, has_a: true, has_b: false }));
    }
}
