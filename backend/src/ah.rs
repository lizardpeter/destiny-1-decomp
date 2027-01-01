//! Activity host (AH): the server that runs an activity instance (a mission, patrol, the
//! tower). The client finds it through BAP 16 (activity host proxy) and opens a second BAP
//! connection to it; after host startup (6 -> 7) the two exchange activity messages.
//!
//! Client -> host: notification 8 (header class 3: base header + u64 BE target AH id),
//! payload built by 0x55FD50:
//! ```text
//! u8 1 | u32 BE message type | u32 BE length | u32 BE (0) | data[length]
//! ```
//! Host -> client: bap_to_client_notification 9 (base header only; push policy 0x565440),
//! payload decoded by 0x55F2C0 (the same codec as activity_host_to_client 100, which the
//! client only relays to the service its header names):
//! ```text
//! u8 1 | u64 BE host id | u32 BE message type | u32 BE length (<= 0x1DF00) | data[length]
//! ```
//! `data` is an engine-type bitstream (decoder 0x2A4AC0), the same encoding as investment
//! messages. The client dispatches host messages through the table at 0x1910480
//! (type -> handler, payload type).

use crate::invest::{self, BitReader, BitWriter, Value};
use tracing::{info, warn};

/// Client -> host message: join request (type 3). Starts with the identity block.
pub const CLIENT_JOIN_REQUEST: u32 = 3;
/// Host -> client message: join result (type 4, handler 0x1018E30 / 0x29C710).
pub const HOST_JOIN_RESULT: u32 = 4;

/// Identity block shared by join request and result (0x100 bytes): i32 nonce, u64 host id,
/// {machine[8], player[8], account, character, fireteam}, optional properties, ...
const TYPE_IDENTITY: &str = "0x80800e98";
/// Join result (0x1A8 bytes): identity, u8 result (0 = joined) @0x100, session id string
/// @0x101, then counters; the client keeps the u16 @0x196 / @0x198.
const TYPE_JOIN_RESULT: &str = "0x80800a58";

pub struct ClientMessage<'a> {
    /// The activity host instance the message is for.
    pub target: u64,
    pub ty: u32,
    pub data: &'a [u8],
}

/// Parse a client -> host notification payload (after the 14-byte header class 3, whose
/// target id is the first 8 bytes of `payload` here).
pub fn parse_client(payload: &[u8]) -> Option<ClientMessage<'_>> {
    let target = u64::from_be_bytes(payload.get(..8)?.try_into().ok()?);
    let p = payload.get(8..)?;
    if *p.first()? != 1 || p.len() < 13 {
        return None;
    }
    let ty = u32::from_be_bytes(p[1..5].try_into().ok()?);
    let len = u32::from_be_bytes(p[5..9].try_into().ok()?) as usize;
    let data = p.get(13..13 + len)?;
    Some(ClientMessage { target, ty, data })
}

/// Host -> client notification payload (see module docs).
pub fn host_payload(host_id: u64, ty: u32, data: &[u8]) -> Vec<u8> {
    let mut out = Vec::with_capacity(17 + data.len());
    out.push(1);
    out.extend_from_slice(&host_id.to_be_bytes());
    out.extend_from_slice(&ty.to_be_bytes());
    out.extend_from_slice(&(data.len() as u32).to_be_bytes());
    out.extend_from_slice(data);
    out
}

/// Host -> client message: entity indices granted to the client (type 0, handler 0x1018800):
/// 384 u32 words, a bitmask OR-ed into the client's set (+0x5EA8); sets the "have entity
/// indices" flag (+0x64AA) the activity manager waits for after joining.
/// How long the client has for a carrier's drop before its squads come without the carrier. Ours: the dropper's own states
/// (`0045af90`) take seconds, and a drop taken by a body that never comes would never end (`001be780`).
const DROP_LIMIT: std::time::Duration = std::time::Duration::from_secs(45);

pub const HOST_ENTITY_INDICES: u32 = 0;
const TYPE_ENTITY_INDICES: &str = "0x80800d64";
const ENTITY_INDEX_WORDS: usize = 384;
/// Words of the entity index space for clients (indices 8192..12287); the rest stay with the
/// host. Each member of an instance gets its own slice: a client's indices are the entities
/// it owns (0xB53BB0 ORs the grant into the simulation's local set), so two members with the
/// same grant both claim each other's replicated entities.
const CLIENT_INDEX_WORDS: std::ops::Range<usize> = 256..384;
/// Slices of the client range: 16 members (a public instance's capacity), 256 indices each.
const CLIENT_INDEX_SLICES: usize = 16;

/// Host -> client message: activity membership (type 11, 0x29D130), 0x5038 bytes:
/// ```text
/// @0 u32 change number (see membership_with), @4 u32 (update id; a change resets the
///    client's +0x64B4)
/// @8 players[20], 0x250 each: identity {machine[8], player[8], account, character,
///    fireteam} (optional), state (optional), @0x248 i8 slot index (optional)
/// @0x2E48 optional fireteam block
/// @0x5028 / @0x502C / @0x5030 optional u20 masks: @0x5028 simulation peers (0xBA3090),
/// @0x502C valid player slots, @0x5030 replicating peers (0xBA3770)
/// ```
/// The client finds itself by machine id among the valid slots (0x2A5520) and then marks
/// itself established (+0x131 bit 0). The membership also carries the host-tabulated region
/// table (@0x2E48) the slice-set manager needs before switching into a region.
pub const HOST_MEMBERSHIP: u32 = 11;
const TYPE_MEMBERSHIP: &str = "0x808009ed";

/// Host-tabulated region table (membership @0x2E48, 0x80800BD7): 40 entries of 0xD8
/// (0x80800C6F), a -1 id ends the list (0x778D60):
/// ```text
/// @0 i32 region (slice-set slot: bubble * 8 + set), @4 i2, @8 {i8, i2 @9 ambassador state,
/// i5 @0xA ambassador slot, bool @0x19 matchmaking threshold reached},
/// @0x20 u20, @0x28 {i8, u20, @0x38 i8[20] per-player transition token, string, i64}
/// ```
/// A region is ready for a player once its entry carries the player's current slice-set
/// transition token (1 for the initial transition) in that player's byte.
/// `regions`: each region a player is in, with every slot's transition token there (0: not in it);
/// `sessions`: the public regions' sessions; `public`: the scenario's public regions.
/// `wipe`: the host's side of a wipe (@0x21C0, 0x80800C93: crate::wipe).
fn region_table(regions: &[(i64, Vec<i64>)], players: usize, sessions: &[RegionSession], public: &[i32], teleport: Option<(u8, i64)>, wipe: (u8, i64)) -> Value {
    use Value::*;
    let peers = (1i64 << players) - 1;
    let mut entries: Vec<Option<Value>> = regions
        .iter()
        .map(|(id, slot_tokens)| {
            let id = *id;
            let tokens: Vec<Option<Value>> =
                (0..players).map(|i| Some(Int(slot_tokens.get(i).copied().unwrap_or(0)))).collect();
            // @0x28 {u8, u20, i8[20] transition tokens, session description (0x808043BC: u8
            // count + bytes; the region session's 78-byte data, as the ambassador reports it),
            // i64 public activity host instance}: what citizens join (0x77CD20)
            let (blob, ah) = match sessions.iter().find(|r| r.region == id) {
                Some(r) => (
                    Struct(vec![
                        Some(Int(r.data.len() as i64)),
                        Some(Array(r.data.iter().map(|&b| Some(Int(b as i64))).collect())),
                    ]),
                    Int(r.host as i64),
                ),
                None => (Struct(vec![Some(Int(0)), Some(Array(vec![]))]), Int(0)),
            };
            Some(Struct(vec![
                Some(Int(id)),
                // @4: 1 for a public region (the live mission host's record, as D1 Reimagined read it
                // from its captures: docs/activity-host-sensors.md)
                Some(Int(public.contains(&(id as i32)) as i64)),
                // {u8, i2 ambassador state (1 assigned), i5 ambassador peer slot, bool @0x19
                // "a player reached the matchmaking threshold": the ambassador stops searching
                // for other public sessions and spins up a new one (0x77C3D0, +0x4A9)}. Nobody
                // else is in the region, so there is nothing to find.
                Some(Struct(vec![Some(Int(0)), Some(Int(1)), Some(Int(0)), Some(Bool(true))])),
                Some(Int(peers)),
                Some(Struct(vec![Some(Int(0)), Some(Int(0)), Some(Array(tokens.clone())), Some(blob), Some(ah)])),
            ]))
        })
        .collect();
    while entries.len() < 40 {
        entries.push(Some(Struct(vec![Some(Int(-1))])));
    }
    // @0x21C8 (0x80800BF9 {u3 state, {u8, i10 slice set, u32 name hash}}): the host's request
    // that the whole group move to a slice set (state 1 asks, 3 finishes); how Bungie's host
    // moved A Guardian Rises from the revive (113) to the highway (112), as D1 Reimagined read
    // it in 01.24 and used it in this build
    let request = teleport.map(|(state, region)| {
        Struct(vec![Some(Int(state as i64)), Some(Struct(vec![Some(Int(0)), Some(Int(region)), Some(Int(0x811c_9dc5))]))])
    });
    let wipe = (wipe != (0, 0)).then(|| Struct(vec![Some(Int(wipe.0 as i64)), Some(Int(wipe.1)), Some(Int(0))]));
    Struct(vec![Some(Array(entries)), wipe, request])
}

/// A region's public session, as its ambassador reported it.
#[derive(Clone)]
pub struct RegionSession {
    /// 78-byte session data (id, host address, security key)
    pub data: Vec<u8>,
    /// the public activity host instance the ambassador started for it
    pub host: u64,
    /// the region it is the session of; only that region's table entry carries it
    pub region: i64,
}

/// The region session description in a client_authoritative_data_update (type 21). The update
/// is delta-encoded against the previous one (0x29D620 -> 0x2C9D20 / 0x2C7FA0, payload type
/// *0x191A300); until that encoding is decoded the description is found by its shape: an
/// 8-bit count 0x4E, then a non-zero 8-byte id and the host's IPv4 address (10.0.2.n).
pub fn find_region_session(data: &[u8]) -> Option<Vec<u8>> {
    // bits past the end read as zero (the encoder drops trailing zero bytes)
    let bit = |i: usize| data.get(i >> 3).map_or(0, |b| (b >> (7 - (i & 7))) & 1);
    let byte_at = |i: usize| (0..8).fold(0u8, |v, k| (v << 1) | bit(i + k));
    let total = data.len() * 8;
    (0..total.saturating_sub(8 + 14 * 8)).find_map(|i| {
        if byte_at(i) != 0x4E {
            return None;
        }
        let d: Vec<u8> = (0..78).map(|k| byte_at(i + 8 + k * 8)).collect();
        (d[..8].iter().any(|&b| b != 0) && d[8] == 10 && d[9] == 0 && d[10] == 2).then_some(d)
    })
}

/// Client authoritative data (type 21 payload: one "present" bit, then 0x80800C56 {properties
/// 0x80800B1F, slice sets 0x80800D9F, ..}). Every member carries a "present" bit and is sent
/// only when it changed since the client's previous update. The slice sets 0x80800D9F are
/// {0x80800D82 current, 0x80800D82 transition target, u8 transition token, u8, i3}, each
/// 0x80800D82 {i10 region (-1: none), u32, i32, i2, i2, u8, region report 0x80800B18}: the
/// target is the region of a transition under way and becomes the current one when it
/// completes (the target is then -1). Every activity client of a machine sends the same data.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct SliceSetReport {
    /// the current and the target region, where this update sent them
    pub regions: [Option<i64>; 2],
    pub token: Option<i64>,
    /// the region of the slot that carries a region session (its ambassador's report)
    pub session_region: Option<i64>,
    /// how far the client is in a wipe (`0x80800C21`: crate::wipe)
    pub wipe: Option<i64>,
}

pub fn slice_set_report(data: &[u8]) -> SliceSetReport {
    let mut out = SliceSetReport::default();
    let mut r = BitReader::new(data);
    if !r.bit() {
        return out;
    }
    let v = invest::decode(&mut r, TYPE_CLIENT_AUTHORITATIVE);
    let member = |v: &Value, i: usize| match v {
        Value::Struct(m) => m.get(i).cloned().flatten(),
        _ => None,
    };
    if let Some(sets) = member(&v, 1) {
        for k in 0..2 {
            let Some(set) = member(&sets, k) else { continue };
            out.regions[k] = member(&set, 0).map(|x| x.int());
            // region report 0x80800B18 {u8, i2, session description {u8 count, bytes}, i64}
            let described = member(&set, 6).and_then(|r| member(&r, 2)).and_then(|d| member(&d, 0)).is_some_and(|n| n.int() > 0);
            if described {
                out.session_region = out.regions[k];
            }
        }
        out.token = member(&sets, 2).map(|x| x.int());
    }
    out.wipe = member(&v, 2).and_then(|w| member(&w, 0)).map(|x| x.int());
    out
}

/// A connection's slice-set state: current region, target region (-1: none), transition token.
#[derive(Clone, Copy, Debug, PartialEq)]
struct SliceSets {
    regions: [i64; 2],
    token: i64,
}

impl SliceSets {
    /// before the client reports: in the start region with the token of its initial transition
    fn start(region: i64) -> Self {
        SliceSets { regions: [region, -1], token: 1 }
    }
    fn apply(mut self, r: &SliceSetReport) -> Self {
        for (k, v) in r.regions.iter().enumerate() {
            if let Some(v) = v {
                self.regions[k] = *v;
            }
        }
        self.token = r.token.unwrap_or(self.token);
        self
    }
    /// the region the host-tabulated table lists the player in: where it is going, else where it is
    fn table_entry(&self) -> (i64, i64) {
        (if self.regions[1] != -1 { self.regions[1] } else { self.regions[0] }, self.token)
    }
}

/// Membership with the given players (identity blocks) in slots 0.., all valid.
/// A player in the activity, as given in its join request (0x80800E98 members 2 and 3).
#[derive(Clone)]
pub struct Player {
    /// {machine[8], player[8], account, character, fireteam} (0x80800C2D)
    pub identity: Value,
    /// {i8, session id, i64, i64, i64, fireteam id @0xA0, i32, i32, machine[8]} (0x80800B1F);
    /// the world controller finds a player's fireteam here (0x75F210)
    pub properties: Option<Value>,
}

/// The host-tabulated regions from each slot's slice set (region, transition token), as its
/// client reported it (`SliceSets::table_entry`); a slot that has not reported is in the start
/// region with token 1, the token of the client's initial transition. A client's slice-set
/// transition completes once the table lists its target region with its token in its slot
/// (0x778D60; "PAH tabulated data now includes us").
fn region_entries(slots: &[Option<(i64, i64)>], start: i64) -> Vec<(i64, Vec<i64>)> {
    let mut out: Vec<(i64, Vec<i64>)> = vec![(start, vec![0; slots.len()])];
    for (i, s) in slots.iter().enumerate() {
        let (region, token) = s.unwrap_or((start, 1));
        let k = match out.iter().position(|(r, _)| *r == region) {
            Some(k) => k,
            None => {
                out.push((region, vec![0; slots.len()]));
                out.len() - 1
            }
        };
        out[k].1[i] = token;
    }
    // the start region stays listed only while someone is in it
    if out.len() > 1 && out[0].1.iter().all(|&t| t == 0) {
        out.remove(0);
    }
    out
}

/// `regions`: the host-tabulated region table (`region_entries`); none for a public instance.
pub fn membership_with(players: &[Player], sessions: &[RegionSession], regions: &[(i64, Vec<i64>)], public: &[i32], teleport: Option<(u8, i64)>, wipe: (u8, i64)) -> Vec<u8> {
    let slots: Vec<Option<Value>> = players
        .iter()
        .enumerate()
        .map(|(i, p)| {
            // slot state 0x80800C56: {properties, ?, ?, ?} (all optional)
            let state = p.properties.clone().map(|pr| Value::Struct(vec![Some(pr)]));
            // @0x248 (i4, optional) is the slot's boot reason (1 = "debug-command", ...), not an
            // index: a member given 1 there is booted by its own client. Left out.
            let _ = i;
            Some(Value::Struct(vec![Some(p.identity.clone()), state, None]))
        })
        .collect();
    let mask = (1i64 << players.len()) - 1;
    // @0 is the membership's change number: the simulation rebuilds its peer list from the
    // peer mask @0x5028 only when it changes (0xBA3090), so a member added later would never
    // be simulated by the others with a constant one. Every membership sent gets a new number.
    static CHANGE: std::sync::atomic::AtomicI64 = std::sync::atomic::AtomicI64::new(1);
    let change = CHANGE.fetch_add(1, std::sync::atomic::Ordering::Relaxed);
    let v = Value::Struct(vec![
        Some(Value::Int(change)),
        Some(Value::Int(1)),
        Some(Value::Array(slots)),
        Some(region_table(regions, players.len(), sessions, public, teleport, wipe)),
        Some(Value::Int(mask)),
        Some(Value::Int(mask)),
        // @0x5030: players whose machines replicate to each other: the simulation's domain
        // watcher (0xBA32D0 -> 0xBA3770) enables a peer's view for entity replication
        // (view +0xB2, the entity database view's "+0xA" the writer 0xB5C530 needs) only
        // with its bit set. With 0 no entity ever left its owner.
        Some(Value::Int(mask)),
    ]);
    // Decoded as an update of the client's current membership (0x2C9AE0): one "present"
    // bit, then the usual engine-type encoding (0x101EB30).
    let mut w = BitWriter::default();
    w.bit(true);
    invest::encode(&mut w, TYPE_MEMBERSHIP, &v);
    w.finish()
}

/// Host -> client message: instance state (type 1, 0x1018990 -> instance +0x50B0 via
/// 0x2A2C60), 0x6B0 bytes (0x80800B8F): bool valid @0, bool @1, bool @2, i64 @8, i32 @0x10,
/// char[64] @0x14, i32 @0x54, u32 @0x58, u32 @0x5C, details @0x60. The activity manager
/// waits for "instantiation" (0x2998F0) until valid is set and @1 is clear.
pub const HOST_INSTANCE: u32 = 1;

/// Host -> client message: world globals state (type 2, handler 0x1018D00, payload 0x80800DC1
/// = 0x80800D68 {bool valid, f32 value}), passed to the world interface (0x2409E0).
/// D1B_WORLD_GLOBAL=<f32> (research) sends it; the value is thought to be the time of day
/// (c_time_of_day_game_system starts at 0.2 with a 3600 s cycle).
pub const HOST_WORLD_GLOBALS: u32 = 2;

/// Host -> client message: claim authority over abandoned entity slots (type 23, handler
/// 0x10190F0 -> world interface slot 0x340; payload 0x80800D58 {u8, u32[384] slot mask, i3}).
/// D1B_CLAIM=<u8>,<i8> (research): hand the client the host's whole slot range (0..8191).
pub const HOST_CLAIM_ABANDONED: u32 = 23;

fn claim_abandoned() -> Option<(u32, Vec<u8>)> {
    let spec = std::env::var("D1B_CLAIM").ok()?;
    let mut it = spec.split(',').map(|x| x.trim().parse::<i64>().unwrap_or(0));
    let (a, b) = (it.next().unwrap_or(0), it.next().unwrap_or(-1));
    let words = (0..ENTITY_INDEX_WORDS).map(|i| Some(Value::Int(if CLIENT_INDEX_WORDS.contains(&i) { 0 } else { 0xFFFF_FFFF }))).collect();
    let mut w = BitWriter::default();
    invest::encode(&mut w, "0x80800d58", &Value::Struct(vec![Some(Value::Int(a)), Some(Value::Array(words)), Some(Value::Int(b))]));
    info!("activity host: claim abandoned entity slots 0..8191 ({a}, {b}) (D1B_CLAIM)");
    Some((HOST_CLAIM_ABANDONED, w.finish()))
}

fn world_globals() -> Option<(u32, Vec<u8>)> {
    let v: f32 = std::env::var("D1B_WORLD_GLOBAL").ok()?.parse().ok()?;
    let mut w = BitWriter::default();
    invest::encode(&mut w, "0x80800dc1", &Value::Struct(vec![Some(Value::Struct(vec![Some(Value::Bool(true)), Some(Value::Float(v))]))]));
    info!("activity host: world globals state {{true, {v}}} (D1B_WORLD_GLOBAL)");
    Some((HOST_WORLD_GLOBALS, w.finish()))
}
/// Scenario to load for an activity index: the scenario name (the activity's named tag, e.g.
/// "act_cosmo_m0_highway"), its checksum (u32 at +0xC of the `:scenario_client` tag, which the
/// client compares with the instance's +0x5C after loading: 0x299B00, "activity checksum
/// mismatch") and its bubble (zone) count (+0x48 of that tag, which must match the instance's
/// +0x10: 0x2A0D20, "invalid host activity state").
///
/// From `analysis/ps4-0133/activities/activities.tsv` (tools/packages/activity_table.py): every
/// activity definition of the client (index = the client's activity index, as in the host startup
/// request) with the scenario data read from the packages. A definition whose scenario name has no
/// plain tag in the packages (the gen-0 patrols `cosmo_patrols_1` and the like) has none.
#[derive(Clone)]
pub struct Scenario {
    pub name: String,
    /// checksum of a private instance; a public one is checked against `checksum_public`
    /// (the client indexes the tag's checksums by its activity client kind: 0x299B00)
    pub checksum: u32,
    pub checksum_public: u32,
    pub bubbles: u32,
    /// the bubbles this scenario has no slice set for (tools/packages/activity_table.py)
    pub absent_bubbles: Vec<u32>,
    /// the region (slice-set slot, bubble * 8 + set) named after the scenario's first phase
    /// (activity_table.py `start_region`), where a story mission starts
    pub start_region: Option<i32>,
    /// the scenario's public regions (the client's PUBnn.nn slice sets)
    pub public_regions: Vec<i32>,
    /// where Bungie's host started the activity, from a live capture (activity_table.py
    /// `capture_starts`)
    pub capture_start: Option<i32>,
}

impl Scenario {
    /// The region the mission host starts the activity in: the live host's where a capture shows
    /// it, else the first phase's slice set, else the one the mission's script begins in, else 0.
    ///
    /// The start of a story mission is a set of its own (set 1 of its bubble in all 24 captured ones; the
    /// prologue's 113). It has no spawn points: the host plays the set's cinematics there (the prologue: the
    /// Ghost revives the Guardian) and then moves the group to the bubble's base set (`leave_phase_start`). A
    /// set that declares no cinematic has nothing to wait for, so the mission starts in the base set.
    pub fn mission_start(&self) -> i32 {
        if let Some(r) = start_slice().filter(|_| crate::script::mission_dir(&self.name).is_some()) {
            return r;
        }
        let live = self.capture_start.or(self.start_region).or_else(|| self.script_start()).unwrap_or(0);
        if self.public_regions.contains(&live) || !self.cinematics_of(live).is_empty() { live } else { live & !7 }
    }

    /// The cinematics a phase set has and its bubble's base set has not.
    fn cinematics_of(&self, set: i32) -> Vec<crate::sensor::RowKey> {
        if set & 7 == 0 { Vec::new() } else { crate::sensor::world_tables().map_or(Vec::new(), |t| t.own_cinematics(&self.name, set)) }
    }
}

impl Scenario {
    fn script_start(&self) -> Option<i32> {
        crate::sensor::world_tables()?.slice_set_of(&self.name, crate::script::start_region(&self.name)?)
    }
}

struct ActivityRow {
    hash: u32,
    scenario: Option<Scenario>,
}

fn parse_activities(text: &str) -> std::collections::HashMap<i32, ActivityRow> {
    let mut lines = text.lines().filter(|l| !l.starts_with('#'));
    let header: Vec<&str> = lines.next().expect("activities.tsv header").split('\t').collect();
    lines
        .map(|l| {
            let r: std::collections::HashMap<&str, &str> = header.iter().copied().zip(l.split('\t')).collect();
            let hex = |k: &str| u32::from_str_radix(r[k], 16).expect("hex");
            let scenario = (r["scenario_tag"] != "-").then(|| Scenario {
                name: r["name"].to_string(),
                checksum: hex("checksum"),
                checksum_public: hex("checksum_public"),
                bubbles: r["bubbles"].parse().expect("bubbles"),
                start_region: (r["start_region"] != "-").then(|| r["start_region"].parse().expect("start_region")),
                absent_bubbles: r["absent_bubbles"].split(',').filter(|v| *v != "-").map(|v| v.parse().expect("absent bubble")).collect(),
                public_regions: r["public_regions"].split(',').filter(|v| *v != "-").map(|v| v.parse().expect("public region")).collect(),
                capture_start: (r["capture_start"] != "-").then(|| r["capture_start"].parse().expect("capture_start")),
            });
            (r["index"].parse().expect("index"), ActivityRow { hash: hex("hash"), scenario })
        })
        .collect()
}

fn activity_table() -> &'static std::collections::HashMap<i32, ActivityRow> {
    static T: std::sync::OnceLock<std::collections::HashMap<i32, ActivityRow>> = std::sync::OnceLock::new();
    T.get_or_init(|| parse_activities(include_str!("../../analysis/ps4-0133/activities/activities.tsv")))
}

pub fn scenario_for(activity_index: i32) -> Option<Scenario> {
    let s = activity_table().get(&activity_index)?.scenario.as_ref()?;
    Some(s.clone())
}

/// Activity hash of an activity index (the client's matchmaking key).
pub fn activity_hash(activity_index: i32) -> Option<u32> {
    Some(activity_table().get(&activity_index)?.hash)
}

const TYPE_INSTANCE: &str = "0x80800e76";

/// Details (0x80800CC5 @0x60): ..., @0x628 char[40] activity (scenario) name: the named tag
/// the client loads (e.g. "act_cosmo_m0_highway"; looked up across package named tables by
/// 0xD8970). The prologue loader reads it through 0x29A5E0 / 0x75F040.
///
/// @0x54 i32 is the region (slice-set slot) the client's initial slice-set transition goes to,
/// @0x58 u32 the spawn group hash handed on with it (0x77FBF0 -> 0x77FD50: transition +0x130 /
/// +0x134); 0x811C9DC5 ("", FNV-1) leaves the spawn to the client's default.
pub fn instance(activity_name: &str, checksum: u32, bubbles: u32, absent: &[u32], activity_index: i32, insertion_point: i32, start_region: i32) -> Vec<u8> {
    let name: Vec<Option<Value>> = activity_name.bytes().take(39).map(|c| Some(Value::Int(c as i64))).collect();
    // @0x620 u16 activity index (read back by 0x78DF40), @0x622 u16 insertion point
    let mut details = vec![None; 10];
    details[7] = Some(Value::Int(activity_index as i64));
    details[8] = Some(Value::Int(insertion_point as i64));
    details.push(Some(Value::Struct(vec![Some(Value::Array(name))])));
    let mut fields = vec![Some(Value::Bool(true)), Some(Value::Bool(false)), Some(Value::Bool(false))];
    // @0x10 bubble count, @0x14 per-bubble state: index of the slice set to load in that
    // bubble (0 = its first; -1 = none, leaving the bubble slot empty; 0x2A0D20). A bubble the
    // scenario has no set for must be -1: the client fails the load on one that is not there.
    fields.push(Some(Value::Int(0))); // @8
    fields.push(Some(Value::Int(bubbles as i64)));
    fields.push(Some(Value::Array((0..bubbles).map(|b| Some(Value::Int(if absent.contains(&b) { -1 } else { 0 }))).collect())));
    fields.push(Some(Value::Int(start_region as i64))); // @0x54
    fields.push(Some(Value::Int(0x811C_9DC5))); // @0x58
    fields.push(Some(Value::Int(checksum as i64))); // @0x5C
    fields.push(Some(Value::Struct(details)));
    let state = Value::Struct(fields);
    let mut w = BitWriter::default();
    invest::encode(&mut w, TYPE_INSTANCE, &Value::Struct(vec![Some(state)]));
    w.finish()
}

/// Host -> client message: sync token (type 27, 0x10193E0, payload 0x80800D31 {i32}); the
/// client stores it (+0x64AC) and echoes it in its type 28. Sent periodically as the host's
/// keep-alive: the client drops the host after 20 s without receiving anything (0x75FB20,
/// connection +0x1EF8 last-received time).
pub const HOST_SYNC_TOKEN: u32 = 27;
const TYPE_SYNC_TOKEN: &str = "0x80800d31";
pub const KEEPALIVE_INTERVAL: std::time::Duration = std::time::Duration::from_secs(5);

/// Host -> client message: client reference message (type 7, 0x29D7E0). Payload
/// (0x2D2B20): reference id 0x808004B1 {u32 group key, i8 (not -1), i16 index in the group},
/// payload type (0x80800046, a type handle), then a value of that type. The client looks the
/// reference up in the client reference manager (0x1071D0) and hands the value to the
/// object's message delegate at entry +0x108 (0x353340). The player (type 0xC) and activity
/// lifetime (type 0x10) references have no delegate there, so their state does not come
/// this way (docs/findings-log.md, 2026-10-14 spawn).
#[allow(dead_code)]
pub const HOST_CLIENT_REFERENCE: u32 = 7;

/// Client -> host: client_authoritative_data_update (delta-encoded client data).
pub const CLIENT_AUTHORITATIVE_DATA_UPDATE: u32 = 21;
const TYPE_CLIENT_AUTHORITATIVE: &str = "0x80800c56";
/// Client -> host: request_peer_reservation (payload 0x80800BB9).
pub const CLIENT_REQUEST_PEER_RESERVATION: u32 = 12;
const TYPE_PEER_RESERVATION: &str = "0x80800bb9";

/// A citizen joining a public instance names the private instance it comes from (properties
/// @0x18) but carries no fireteam id (identity member 5, properties @0xA0: 0). The fireteam id
/// is what the world controller groups players by (0x75F210, "fireteam_from_player"), and the
/// simulation only creates a remote player once it has one (0xBA6830): the public host gives
/// the player the fireteam id it has in its private instance.
fn inherit_fireteam(all: &std::collections::HashMap<u64, Instance>, p: &mut Player) {
    let int_at = |v: &Option<Value>, i: usize| match v {
        Some(Value::Struct(f)) => match f.get(i) {
            Some(Some(Value::Int(n))) => Some(*n),
            _ => None,
        },
        _ => None,
    };
    let props = p.properties.clone();
    if int_at(&props, 5) != Some(0) {
        return;
    }
    let Some(parent) = int_at(&props, 3).filter(|&n| n != 0) else { return };
    let machine = machine_of(&p.identity);
    let Some(fireteam) = all.get(&(parent as u64)).and_then(|i| {
        i.members
            .iter()
            .find(|(_, q, _)| machine_of(&q.identity) == machine)
            .and_then(|(_, q, _)| int_at(&q.properties, 5).or_else(|| int_at(&Some(q.identity.clone()), 4)))
    }) else {
        return;
    };
    if fireteam == 0 {
        return;
    }
    info!("activity host: player from instance {parent:#x} keeps fireteam {fireteam:#x}");
    if let Some(Value::Struct(f)) = p.properties.as_mut() {
        f[5] = Some(Value::Int(fireteam));
    }
    if let Value::Struct(f) = &mut p.identity {
        if f.len() > 4 {
            f[4] = Some(Value::Int(fireteam));
        }
    }
}

/// The machine id (first member) of an identity block 0x80800C2D.
fn machine_of(identity: &Value) -> Option<Value> {
    match identity {
        Value::Struct(f) => f.first().cloned().flatten(),
        _ => None,
    }
}

/// Instance kinds (host startup blob byte 4; the client's activity client kind + 1).
pub const INSTANCE_PRIVATE: u8 = 1;
pub const INSTANCE_PUBLIC: u8 = 2;

/// Host messages pushed to a connection from elsewhere (another member joining, ...).
pub type Push = tokio::sync::mpsc::UnboundedSender<(u32, Vec<u8>)>;

/// An activity host instance: created by a host startup (the session host's activity
/// client), joined by every member's activity client (one BAP connection each).
struct Instance {
    activity: (i32, i32),
    /// instance kind from the host startup (INSTANCE_PRIVATE / INSTANCE_PUBLIC)
    kind: u8,
    /// (connection id, player, push channel), in slot order; a reserved slot (requested by
    /// the session host for a fireteam member that has not joined yet) has connection 0 and
    /// no channel
    members: Vec<(u64, Player, Option<Push>)>,
    /// a mission host: its public regions' sessions, each once its ambassador reported it
    sessions: Vec<RegionSession>,
    /// a public instance: the region it hosts (the one its starter was heading for)
    public_region: Option<i64>,
    /// each member connection's slice sets, from its client's authoritative data updates
    slice_sets: std::collections::HashMap<u64, SliceSets>,
    /// the host's slice-set request for the whole group (the host teleport): (state, region);
    /// state 1 asks, 3 finishes, then it is dropped
    teleport: Option<(u8, i64)>,
    /// the slice sets the party has been in, in the order in which it first came to them
    way: Vec<i32>,
    wipe: crate::wipe::Wipe,
    /// a mission host: what its members' clients told a public area's host, by member connection (`tell_mission`)
    inbox: std::collections::HashMap<u64, Vec<Vec<u8>>>,
}

impl Instance {
    fn membership(&self) -> Vec<u8> {
        let players: Vec<Player> = self.members.iter().map(|(_, p, _)| p.clone()).collect();
        let public = scenario_for(self.activity.0).map(|s| s.public_regions).unwrap_or_default();
        membership_with(&players, &self.sessions, &self.regions(), &public, self.teleport, self.wipe.host_state())
    }
    /// The host-tabulated regions. Only the mission host keeps them: a live public instance's
    /// membership had no region record at all (docs/activity-host-sensors.md).
    fn regions(&self) -> Vec<(i64, Vec<i64>)> {
        if self.kind == INSTANCE_PUBLIC {
            return Vec::new();
        }
        let slots: Vec<Option<(i64, i64)>> = self.members.iter().map(|(c, _, _)| self.slice_sets.get(c).map(|s| s.table_entry())).collect();
        region_entries(&slots, self.start_region() as i64)
    }
    fn start_region(&self) -> i32 {
        match self.public_region {
            Some(r) => r as i32,
            None => start_region(self.kind, self.activity.0),
        }
    }
    /// The region a member connection is heading for or in.
    fn region_of(&self, connection: u64) -> i64 {
        self.slice_sets.get(&connection).map_or(self.start_region() as i64, |s| s.table_entry().0)
    }
    /// Send the current membership to every member except `skip`.
    fn push_membership(&self, skip: u64) -> Vec<u8> {
        let m = self.membership();
        for (c, _, push) in &self.members {
            if *c != skip {
                if let Some(push) = push {
                    let _ = push.send((HOST_MEMBERSHIP, m.clone()));
                }
            }
        }
        m
    }
}

/// The region an instance of an activity starts in: the mission host's (`Scenario::mission_start`).
/// A public instance hosts the region its starter was heading for (`Instance::public_region`, set when that player joins);
/// before that, region 0.
fn start_region(kind: u8, activity_index: i32) -> i32 {
    match (kind, scenario_for(activity_index)) {
        (INSTANCE_PRIVATE, Some(sc)) => sc.mission_start(),
        _ => 0,
    }
}

/// The mission host of the player on `machine` who joins instance `me` of an activity: the
/// latest earlier instance of that activity that is not a public one and has that machine
/// (a public instance's client asks with insertion point -1, so only the index is compared).
fn mission_host_of(all: &std::collections::HashMap<u64, Instance>, me: u64, activity: i32, machine: &Option<Value>) -> Option<u64> {
    all.iter()
        .filter(|(id, i)| **id < me && i.activity.0 == activity && i.kind != INSTANCE_PUBLIC)
        .filter(|(_, i)| i.members.iter().any(|(_, p, _)| machine_of(&p.identity) == *machine))
        .map(|(id, _)| *id)
        .max()
}

/// Which rows of a world a host has. A public area's: those of the area's own scripts, and what is loaded everywhere. The mission's: all others.
fn ours(kind: u8, t: &crate::sensor::WorldTables, world: &str, group: u32) -> impl Fn(&crate::sensor::RowKey) -> bool {
    let area = crate::script::area_rows(world);
    let everywhere = if kind == INSTANCE_PUBLIC { t.everywhere(world, group) } else { Default::default() };
    move |k| match kind {
        INSTANCE_PUBLIC => area.contains(k) || everywhere.contains(&k.group),
        _ => !area.contains(k),
    }
}

/// The region the player on `machine` is heading for, as its mission host knows it.
fn heading_for(mission: &Instance, machine: &Option<Value>) -> i64 {
    let slot = mission.members.iter().find(|(_, p, _)| machine_of(&p.identity) == *machine);
    slot.map_or(mission.start_region() as i64, |(c, _, _)| mission.region_of(*c))
}

fn instances() -> &'static std::sync::Mutex<std::collections::HashMap<u64, Instance>> {
    static I: std::sync::OnceLock<std::sync::Mutex<std::collections::HashMap<u64, Instance>>> = std::sync::OnceLock::new();
    I.get_or_init(Default::default)
}

static NEXT_CONNECTION: std::sync::atomic::AtomicU64 = std::sync::atomic::AtomicU64::new(1);

/// Per-connection activity host state.
pub struct Host {
    logged: std::collections::HashSet<u32>,
    /// From the host startup request (or the instance this connection joined): activity index
    /// and insertion point.
    activity: Option<(i32, i32)>,
    /// instance kind (startup blob byte 4): 1 private, 2 public
    kind: u8,
    joined: bool,
    sync_token: i64,
    /// Instance this connection talks to, and its own id and push channel.
    instance: u64,
    connection: u64,
    push: Option<Push>,
    /// The world's sensor rows (message 5), from the join on.
    rows: Option<crate::sensor::RowTable>,
    /// The joining client's 8-byte machine id (join request identity).
    machine: Option<Value>,
    /// When the lifetime went active, and whether the activity has completed.
    live_since: Option<std::time::Instant>,
    completed: bool,
    /// The tutorial's chest has been opened in this run.
    chest_opened: bool,
    /// The player's character and what it did, for the scoreboard.
    character: Option<u64>,
    score: crate::scoreboard::Score,
    /// The start slice set's cinematics still to play, and the one playing (P0032).
    cinematics: Vec<crate::sensor::RowKey>,
    playing: Option<crate::sensor::RowKey>,
    opened_with: std::collections::HashSet<crate::sensor::RowKey>,
    logged_bodies: std::collections::HashSet<(u32, String)>,
    /// rows a client incident has named (a trigger: its first report)
    named_rows: std::collections::HashSet<crate::sensor::RowKey>,
    /// the last arming given a fired trigger
    arming: u16,
    logged_squad_sense: bool,
    /// what the scripts have made of each squad, and what the client's senses say of it
    squads: std::collections::HashMap<crate::sensor::RowKey, crate::squads::Squad>,
    squad_life: std::collections::HashMap<crate::sensor::RowKey, crate::squads::Life>,
    squad_tally: std::collections::HashMap<crate::sensor::RowKey, crate::squads::Tally>,
    /// the named members placed by their own rows, and what the client's senses say of them
    members: std::collections::BTreeMap<crate::sensor::RowKey, crate::members::Member>,
    member_senses: std::collections::HashMap<crate::sensor::RowKey, crate::members::Sense>,
    /// since when each carrier is letting squads go
    drops: std::collections::BTreeMap<crate::sensor::RowKey, std::time::Instant>,
    /// when the activity ends after its results (end_game)
    ends_at: Option<std::time::Instant>,
    /// the groups the mission's scripts run: a squad of theirs is there only when they place it
    script_groups: std::collections::HashSet<u32>,
    /// each sequence's last step
    sequences: std::collections::HashMap<crate::sensor::RowKey, crate::sensor::SequenceState>,
    /// the devices with rows of their own that the scripts have moved: the last stamp of each
    devices: std::collections::HashMap<crate::sensor::RowKey, i16>,
    /// the slice sets last told to the scripts (`tell_areas`)
    told_areas: (Vec<i32>, Vec<i32>),
    /// what the scripts have done to each object
    objects: std::collections::HashMap<crate::sensor::RowKey, crate::sensor::ObjectState>,
    /// the mission's scripts, and the cinematic a script started
    script: Option<crate::script::Shared>,
    script_cinematic: Option<crate::sensor::RowKey>,
    /// a cinematic a script started that is in another slice set, and that set
    cinematic_there: Option<(crate::sensor::RowKey, i32)>,
    /// the slice set the group left for a cinematic, to go back to
    left_for_cinematic: Option<i32>,
    /// how far this connection has followed the instance's wipe, and the slice set the running phase is in
    wiping: crate::wipe::Step,
    phase_set: Option<i32>,
    /// how often each loot row stopped dropping, and the incidents this host has said
    loot_epochs: std::collections::HashMap<crate::sensor::RowKey, i64>,
    incidents_said: u32,
    /// messages for the client that wait for the next tick
    outbox: Vec<(u32, Vec<u8>)>,
}

impl Default for Host {
    fn default() -> Self {
        Host {
            logged: Default::default(),
            activity: None,
            kind: INSTANCE_PRIVATE,
            joined: false,
            sync_token: 0,
            instance: 0,
            connection: NEXT_CONNECTION.fetch_add(1, std::sync::atomic::Ordering::Relaxed),
            push: None,
            rows: None,
            machine: None,
            live_since: None,
            completed: false,
            chest_opened: false,
            character: None,
            score: Default::default(),
            cinematics: Vec::new(),
            playing: None,
            logged_bodies: Default::default(),
            named_rows: Default::default(),
            arming: 0,
            squads: Default::default(),
            squad_life: Default::default(),
            squad_tally: Default::default(),
            members: Default::default(),
            member_senses: Default::default(),
            drops: Default::default(),
            ends_at: None,
            script_groups: Default::default(),
            logged_squad_sense: false,
            objects: Default::default(),
            sequences: Default::default(),
            devices: Default::default(),
            told_areas: Default::default(),
            script: None,
            script_cinematic: None,
            opened_with: Default::default(),
            cinematic_there: None,
            left_for_cinematic: None,
            wiping: Default::default(),
            phase_set: None,
            loot_epochs: Default::default(),
            incidents_said: 0,
            outbox: Vec::new(),
        }
    }
}

impl Drop for Host {
    fn drop(&mut self) {
        if let Some(w) = &self.script {
            w.lock().unwrap().stop = true;
        }
        // leave the instance; the others get the membership without this player
        let mut all = instances().lock().unwrap();
        if let Some(inst) = all.get_mut(&self.instance) {
            let before = inst.members.len();
            inst.members.retain(|(c, _, _)| *c != self.connection);
            if inst.members.len() != before {
                info!("activity host: instance {:#x}: a player left ({} remain)", self.instance, inst.members.len());
                let m = inst.membership();
                for (_, _, push) in &inst.members {
                    if let Some(push) = push {
                        let _ = push.send((HOST_MEMBERSHIP, m.clone()));
                    }
                }
            }
        }
    }
}

impl Host {
    /// Periodic host message once the client has joined.
    pub fn keepalive(&mut self) -> Vec<(u32, Vec<u8>)> {
        if !self.joined {
            return Vec::new();
        }
        self.sync_token += 1;
        let mut w = BitWriter::default();
        invest::encode(&mut w, TYPE_SYNC_TOKEN, &Value::Struct(vec![Some(Value::Int(self.sync_token))]));
        vec![(HOST_SYNC_TOKEN, w.finish())]
    }

    /// The sensor rows' frame due now, if any (called every sensor::TICK).
    /// Run the mission's scripts (crate::script, P0033) on the mission host.
    /// A public area's host runs the scripts of that area: who lives there.
    fn start_scripts(&mut self, world: &str) {
        if self.script.is_some() {
            return;
        }
        let area: Option<std::collections::HashSet<u32>> = (self.kind == INSTANCE_PUBLIC).then(|| self.rows.as_ref().map_or(Default::default(), |t| t.groups().into_iter().collect()));
        let found = match &area {
            Some(groups) => crate::script::ambient_dir(groups),
            None => crate::script::mission_dir(world).map(|d| (world.to_string(), d)),
        };
        let Some((world, dir)) = found else {
            info!("activity host: no scripts for {world}{}", if area.is_some() { ", a public area" } else { "" });
            if area.is_none() {
                self.people_the_tower();
            }
            return;
        };
        let world = world.as_str();
        let mission = match crate::script::Mission::load(world, &dir) {
            Ok(mut m) => {
                if let Some(groups) = &area {
                    m.keep(groups);
                }
                m
            }
            Err(e) => {
                warn!("activity host: scripts: {world}: {e}");
                return;
            }
        };
        let mut groups: std::collections::HashSet<u32> = mission.encounter_groups().collect();
        groups.insert(mission.group);
        let names = match crate::script::RowNames::load(&crate::script::rows_file(), &groups) {
            Ok(n) => n,
            Err(e) => {
                warn!("activity host: scripts: rows.tsv: {e}");
                return;
            }
        };
        info!("activity host: scripts: {world}: phases {:?}", mission.phase_names());
        self.script_groups = groups;
        self.declare_squads();
        let shared: crate::script::Shared = Default::default();
        let from = start_slice().and_then(|r| crate::sensor::world_tables()?.region(world, r));
        crate::script::start(std::sync::Arc::new(mission), std::sync::Arc::new(names), shared.clone(), from);
        self.script = Some(shared);
    }

    /// In a public area the client reports what happens to that area's host alone: that the player is in the world, the
    /// triggers, kills and objects used. The mission's scripts wait for the same reports on its own host, so they go there too (taken
    /// up with its next tick). False: this is the mission's host, or there is none.
    fn tell_mission(&self, incident: &[u8]) -> bool {
        if self.kind != INSTANCE_PUBLIC {
            return false;
        }
        let mut all = instances().lock().unwrap();
        let mission = mission_host_of(&all, self.instance, self.activity.map_or(-1, |a| a.0), &self.machine);
        let Some(inst) = mission.and_then(|m| all.get_mut(&m)) else { return false };
        let Some(slot) = inst.members.iter().find(|(c, p, _)| *c != 0 && machine_of(&p.identity) == self.machine).map(|m| m.0) else { return false };
        inst.inbox.entry(slot).or_default().push(incident.to_vec());
        true
    }

    /// Take up what `tell_mission` left.
    fn read_inbox(&mut self) {
        let told = instances().lock().unwrap().get_mut(&self.instance).and_then(|i| i.inbox.remove(&self.connection));
        for data in told.unwrap_or_default() {
            let answers = self.on_client(&ClientMessage { target: self.instance, ty: CLIENT_INCIDENT, data: &data });
            self.outbox.extend(answers);
        }
    }

    /// Apply what the scripts asked for since the last tick.
    fn script_tick(&mut self) {
        let Some(w) = self.script.clone() else { return };
        self.tell_areas();
        let commands = std::mem::take(&mut w.lock().unwrap().commands);
        for c in commands {
            use crate::script::Command;
            match c {
                Command::Lifetime(s) => {
                    if let Some(t) = self.rows.as_mut() {
                        t.set_lifetime(s);
                    }
                    if s == crate::sensor::lifetime::ACTIVE {
                        self.live_since.get_or_insert_with(std::time::Instant::now);
                    }
                }
                Command::Objective(k, o) => {
                    let ok = self.rows.as_mut().is_some_and(|t| t.set_value(k, o.value()));
                    let nav = o.waypoint.filter(|_| o.shown()).map_or(String::new(), |w| {
                        let nav = w.nav.and_then(crate::objectives::nav_point);
                        format!(", waypoint {}/{} {nav:?}", w.target.kind, w.target.index)
                    });
                    let count = o.progress.filter(|_| o.shown()).map_or(String::new(), |p| format!(", {} of {}", p.current, p.total));
                    info!("activity host: objective {:#010x}/32/{} stage {}{nav}{count}{}", k.group, k.index, o.stage, if ok { "" } else { " (not in the table)" });
                }
                Command::Cinematic(k) => {
                    if !self.play_script_cinematic(k) {
                        self.go_to_cinematic(k);
                    }
                }
                Command::Object(k, op) if k.kind == crate::sensor::kind::DEVICE => {
                    if let crate::script::ObjectOp::DevicePosition(p) | crate::script::ObjectOp::SnapDevice(p) = op {
                        self.move_device(k, p, matches!(op, crate::script::ObjectOp::SnapDevice(_)));
                    }
                }
                Command::Object(k, op) => {
                    use crate::script::ObjectOp;
                    let o = self.objects.entry(k).or_default();
                    match op {
                        ObjectOp::Create => {
                            o.incarnation += 1;
                            o.present = true;
                        }
                        // The client deletes an object it senses only when a higher incarnation comes,
                        // and makes none while the row says it is not present (`001238f0`).
                        ObjectOp::Destroy => {
                            o.incarnation += 1;
                            o.present = false;
                        }
                        ObjectOp::Enable | ObjectOp::Disable => {
                            let open = op == ObjectOp::Enable;
                            o.arming += i64::from(o.enabled.is_some());
                            o.enabled = Some(open);
                            // one that no script ever made (a patrol's beacon) is there once somebody may use it
                            if open && o.incarnation == 0 {
                                (o.incarnation, o.present) = (1, true);
                            }
                        }
                        ObjectOp::DevicePower(power) => {
                            let d = o.device.get_or_insert_with(Default::default);
                            (d.powered, d.power) = (d.powered + 1, power);
                        }
                        ObjectOp::Icon(kind, number) => o.marker = Some(crate::sensor::Marker { shown: o.marker.is_none_or(|m| m.shown), kind, number }),
                        ObjectOp::Marker(shown) => o.marker = Some(crate::sensor::Marker { shown, ..o.marker.unwrap_or(crate::sensor::Marker { shown, kind: -1, number: -1 }) }),
                        ObjectOp::Carryable => o.carryable = true,
                        ObjectOp::DevicePosition(position) | ObjectOp::SnapDevice(position) => {
                            let d = o.device.get_or_insert_with(Default::default);
                            d.moves += 1;
                            d.snaps += i64::from(matches!(op, ObjectOp::SnapDevice(_)));
                            d.position = position;
                        }
                    }
                    let o = *o;
                    let ok = self.rows.as_mut().is_some_and(|t| t.set_value(k, crate::sensor::object_value(&o)));
                    info!("activity host: object {:08X}/4/{}: {op:?} -> {o:?}{}", k.group, k.index, if ok { "" } else { " (not in the table)" });
                    if let Some(offer) = crate::loot::at_object(k).filter(|_| op == ObjectOp::Create) {
                        self.offer_loot(offer);
                    }
                }
                Command::Sequence(k, op) => {
                    use crate::script::SequenceOp;
                    let stamp = self.rows.as_ref().map_or(0, |t| t.stamp(std::time::Instant::now()));
                    let s = self.sequences.entry(k).or_default();
                    match op {
                        SequenceOp::Start => s.play(stamp),
                        SequenceOp::Stop => s.stop(),
                        SequenceOp::Switch(mask) => s.switch = Some(mask),
                    }
                    let s = *s;
                    let ok = self.rows.as_mut().is_some_and(|t| t.set_value(k, s.value()));
                    info!("activity host: sequence {:08X}/5/{} {op:?} (step {}){}", k.group, k.index, s.step, if ok { "" } else { " (not in the table)" });
                }
                Command::TriggerGroup(k, volume, on) => {
                    let ok = self.rows.as_mut().is_some_and(|t| t.set_value(k, crate::sensor::trigger_group_value(volume, on)));
                    info!("activity host: trigger group {:08X}/30/{}: volume {} {}{}", k.group, k.index, volume.index, if on { "on" } else { "off" }, if ok { "" } else { " (not in the table)" });
                }
                Command::Place(k) => {
                    // the live host's first placement was generation 1; BullShcript's place()
                    // leaves the wave alone, so a squad placed again keeps it
                    // (one put away since comes anew)
                    let s = self.squad(k);
                    let away = matches!(s.none.take(), Some(crate::squads::NoBodies::Removed | crate::squads::NoBodies::Killed));
                    s.generation = if away { s.generation + 1 } else { s.generation.max(1) };
                    s.mode = crate::members::PLACED;
                    self.send_squad(k);
                }
                Command::Respawn(k) => {
                    // a squad nobody placed before is placed by it (the Vault of Glass's scripts bring theirs so)
                    let s = self.squad(k);
                    s.generation += 1;
                    (s.none, s.mode) = (None, crate::members::PLACED);
                    self.send_squad(k);
                }
                Command::SquadAway(k, killed) => {
                    use crate::squads::NoBodies;
                    let s = self.squad(k);
                    s.generation += 1;
                    s.none = Some(if killed { NoBodies::Killed } else { NoBodies::Removed });
                    self.send_squad(k);
                    for (m, _) in crate::squads::members(k) {
                        if self.members.get(&m).is_some_and(|m| m.up) {
                            self.member_command(m, crate::script::MemberOp::Away(killed));
                        }
                    }
                }
                Command::Member(k, op) => {
                    self.member_command(k, op);
                }
                Command::SquadObjective(k, o) => {
                    let s = self.squad(k);
                    if s.objective != Some(o) {
                        (s.objective, s.task) = (Some(o), None);
                        self.send_squad(k);
                    }
                }
                Command::SquadTask(k, name) => {
                    let s = self.squad(k);
                    match s.objective.and_then(|o| crate::squads::task(o, &name)) {
                        Some(t) => {
                            s.task = Some(t);
                            self.send_squad(k);
                        }
                        None => warn!("activity host: squad {:08X}/1/{}: its objective has no task {name:?}", k.group, k.index),
                    }
                }
                Command::SquadTaskAt(k, index) => {
                    let s = self.squad(k);
                    match s.objective.and_then(|o| crate::squads::task_at(o, index)) {
                        Some(t) => {
                            s.task = Some(t);
                            self.send_squad(k);
                        }
                        None => warn!("activity host: squad {:08X}/1/{}: its objective has no task {index}", k.group, k.index),
                    }
                }
                Command::SquadCounts(k, counts) => {
                    self.squad(k).counts = Some(counts);
                    self.send_squad(k);
                }
                Command::Phase { index, name, region, hard_wipe } => self.phase_begins(index, &name, region.as_deref(), hard_wipe),
                Command::RespawnPoint(point) => {
                    info!("activity host: players come back at {point:x?}");
                    if let Some(t) = self.rows.as_mut() {
                        t.note_lifetime(|n| n.respawn = point);
                    }
                }
                Command::MoveParty(set) => {
                    // The request moves the whole group, so only when nobody is in that bubble or on the way there; and
                    // while nobody is anywhere yet the mission begins there by itself.
                    let away = instances().lock().unwrap().get(&self.instance).is_some_and(|i| {
                        let mut of = i.slice_sets.values().flat_map(|s| s.regions).filter(|r| *r >= 0).peekable();
                        of.peek().is_some() && of.all(|r| r >> 3 != set as i64 >> 3)
                    });
                    if away {
                        info!("activity host: the party moves on to slice set {set}; teleport request (1)");
                        self.move_group(set);
                    }
                }
                Command::Reset(k) => self.reset_row(k),
                Command::Rearm(k) => {
                    self.rearm(k);
                }
                Command::Disarm(k) => {
                    let off = Value::Struct(vec![Some(Value::Bool(false)), Some(Value::Int(0))]);
                    if let Some(t) = self.rows.as_mut() {
                        t.set_value(k, off);
                    }
                }
                Command::Loot(k, drops) => {
                    let epoch = self.loot_epochs.entry(k).or_default();
                    *epoch += i64::from(!drops);
                    let v = crate::sensor::loot_value(drops, *epoch);
                    let ok = self.rows.as_mut().is_some_and(|t| t.set_value(k, v));
                    info!("activity host: loot {:08X}/35/{}: {}{}", k.group, k.index, if drops { "drops" } else { "no longer drops" }, if ok { "" } else { " (not in the table)" });
                }
                Command::Announce(name) => self.announce(name),
                Command::PatrolMission { reputation, glimmer, xp, incident } => {
                    let paid = crate::rewards::patrol_mission(reputation, glimmer, xp);
                    info!("activity host: a patrol mission is done: {reputation} Vanguard reputation, {glimmer} Glimmer and {xp} experience {}", if paid { "paid" } else { "not paid" });
                    if let Some(name) = incident {
                        self.say_mission_done(name);
                    }
                }
                Command::Restarted => {
                    if let Some(i) = instances().lock().unwrap().get_mut(&self.instance) {
                        i.wipe.begun(self.connection);
                    }
                }
                Command::Complete => self.complete(),
                Command::EndGame(after) => {
                    self.send_scoreboard();
                    if let Some(t) = self.rows.as_mut() {
                        t.set_lifetime(crate::sensor::lifetime::RESULTS);
                    }
                    self.ends_at = Some(std::time::Instant::now() + std::time::Duration::from_secs_f64(after.max(0.0)));
                }
            }
        }
    }

    fn phase_begins(&mut self, index: usize, name: &str, region: Option<&str>, hard_wipe: bool) {
        self.phase_set = region.and_then(|r| {
            let t = crate::sensor::world_tables()?;
            t.slice_set_of(t.activity(self.activity?.0)?.0, crate::script::hash_of(r))
        });
        let bubble = self.phase_set.or(self.slice_set()).map_or(-1, |s| s >> 3);
        info!("activity host: script phase {name} (region {region:?}, slice set {:?}){}", self.phase_set, if hard_wipe { "; a darkness zone" } else { "" });
        let Some(t) = self.rows.as_mut() else { return };
        t.note_lifetime(|n| (n.phase, n.dark) = (Some((index, crate::script::fnv1(name), bubble)), hard_wipe));
        if !t.set_hard_wipe(hard_wipe, None, std::time::Instant::now()) && hard_wipe {
            warn!("activity host: this world has no hard-wipe globals: players come back by themselves");
        }
        if let Some(i) = instances().lock().unwrap().get_mut(&self.instance) {
            i.wipe.dark = hard_wipe.then_some(bubble);
        }
    }

    /// Follow the instance's wipe (crate::wipe): each connection does its own part of every step.
    fn wipe_tick(&mut self) {
        use crate::wipe::Step;
        let now = std::time::Instant::now();
        if self.script.is_none() {
            return;
        }
        let (step, dark, down) = {
            let mut all = instances().lock().unwrap();
            let Some(i) = all.get_mut(&self.instance) else { return };
            let players: Vec<u64> = i.members.iter().map(|m| m.0).filter(|c| *c != 0).collect();
            let there = i.wipe.dark.is_none_or(|b| b < 0 || players.iter().all(|c| i.slice_sets.get(c).is_none_or(|s| s.regions[0] >> 3 == b as i64 && s.regions[1] == -1)));
            if i.wipe.advance(&players, there, now) {
                i.push_membership(0);
            }
            (i.wipe.step(), i.wipe.dark, i.wipe.somebody_down())
        };
        if let Some(w) = &self.script {
            w.lock().unwrap().somebody_down = down;
        }
        if step == std::mem::replace(&mut self.wiping, step) {
            return;
        }
        info!("activity host: wipe: {step:?}");
        match step {
            Step::Countdown => {
                if let Some(t) = self.rows.as_mut() {
                    t.set_hard_wipe(true, Some(crate::wipe::COUNTDOWN.as_millis() as i64 / 100), now);
                }
            }
            Step::PuttingBack => {
                if let Some(t) = self.rows.as_mut() {
                    t.set_lifetime(crate::sensor::lifetime::NONE);
                    t.set_hard_wipe(true, None, now);
                }
                if let Some(w) = &self.script {
                    w.lock().unwrap().wipes += 1;
                }
                // back to where the phase begins, if that is another bubble
                if let Some(set) = self.phase_set.filter(|s| dark.is_some() && self.slice_set().is_some_and(|now| now >> 3 != s >> 3)) {
                    info!("activity host: the phase begins in slice set {set}; teleport request (1)");
                    self.move_group(set);
                }
            }
            Step::Returning => {
                if let Some(t) = self.rows.as_mut() {
                    t.set_lifetime(crate::sensor::lifetime::ACTIVE);
                }
            }
            _ => {}
        }
    }

    /// Send a device row to a position.
    /// The next of this host's own incidents: a number, and who says it (kind 2, an activity host, and its id). The client plays an
    /// incident's line only when that id is of the host its player is with (`0024a500`, D1 Reimagined's reading).
    fn incident_head(&mut self) -> Value {
        self.incidents_said = self.incidents_said.wrapping_add(1);
        let mut b = [0u8; 24];
        b[..4].copy_from_slice(&self.incidents_said.to_le_bytes());
        b[8] = 2;
        b[16..].copy_from_slice(&self.instance.to_le_bytes());
        crate::invest::from_image(INCIDENT_HEAD, &b)
    }

    /// Say an incident by its name's hash: a line of the mission's announcer. Only one whose body is the head alone.
    fn announce(&mut self, name: u32) {
        let Some((&t, _)) = incident_names().iter().find(|(_, (hash, _))| *hash == name) else {
            warn!("activity host: there is no incident {name:08x}");
            return;
        };
        let mut w = BitWriter::default();
        invest::encode(&mut w, INCIDENT_HEAD, &self.incident_head());
        self.outbox.push((CLIENT_INCIDENT, encode_envelope(&Incidents { incidents: vec![t], body: w.finish() })));
        info!("activity host: says incident {t} ({name:08x})");
    }

    /// A patrol's mission is done: `bounty_complete` and the incident of its kind in one message (as in a capture D1 Reimagined
    /// has), about this player.
    fn say_mission_done(&mut self, name: u32) {
        let index = |hash| incident_names().iter().find(|(_, (h, _))| *h == hash).map(|(t, _)| *t);
        let (Some(done), Some(of)) = (index(crate::script::fnv1("bounty_complete")), index(name)) else {
            warn!("activity host: there is no incident {name:08x}");
            return;
        };
        let machine: Vec<u8> = match &self.machine {
            Some(Value::Array(a)) => a.iter().map(|v| v.as_ref().map_or(0, |v| v.int() as u8)).collect(),
            _ => Vec::new(),
        };
        // {head, a name (none), two numbers (0), the player's record}: which the event or the bounty fills in, open for these
        let mut b = [0u8; 0x50];
        b[0x18..0x1C].copy_from_slice(&(crate::sensor::NONE_HASH as u32).to_le_bytes());
        for (to, from) in b[0x28..0x30].iter_mut().zip(machine) {
            *to = from;
        }
        b[0x38..0x40].copy_from_slice(&self.instance.to_le_bytes());
        (b[0x49], b[0x4A]) = (3, 1);
        let mut body = crate::invest::from_image(EVENT_BODY, &b);
        if let Value::Struct(f) = &mut body {
            f[0] = Some(self.incident_head());
        }
        let mut w = BitWriter::default();
        invest::encode(&mut w, EVENT_BODY, &body);
        self.outbox.push((CLIENT_INCIDENT, encode_envelope(&Incidents { incidents: vec![done, of], body: w.finish() })));
        info!("activity host: says incidents {done} and {of}: a patrol mission is done");
    }

    fn move_device(&mut self, k: crate::sensor::RowKey, position: f32, snap: bool) {
        let stamp = self.devices.entry(k).or_default();
        *stamp = stamp.saturating_add(1);
        let stamp = *stamp;
        let ok = self.rows.as_mut().is_some_and(|t| t.set_value(k, crate::sensor::device_value(position, stamp, snap)));
        info!("activity host: device {:08X}/22/{}: to {position} (stamp {stamp}){}", k.group, k.index, if ok { "" } else { " (not in the table)" });
    }

    /// Tell the scripts where the players are, when that has changed: the groups of the slice sets they are in, and of
    /// those that each of them is in or beyond, in the order in which the party first came to them.
    fn tell_areas(&mut self) {
        let Some(w) = self.script.clone() else { return };
        let (now, passed) = {
            let mut all = instances().lock().unwrap();
            let Some(i) = all.get_mut(&self.instance) else { return };
            let start = i.start_region() as i32;
            let at: Vec<i32> = i.members.iter().filter(|m| m.0 != 0).map(|m| i.slice_sets.get(&m.0).map_or(start, |s| s.regions[0] as i32)).filter(|r| *r >= 0).collect();
            if i.way.is_empty() {
                i.way.push(start);
            }
            for r in &at {
                if !i.way.contains(r) {
                    i.way.push(*r);
                }
            }
            let last = at.iter().filter_map(|r| i.way.iter().position(|w| w == r)).min();
            let (mut now, passed) = (at, last.map_or(Vec::new(), |l| i.way[..=l].to_vec()));
            now.sort();
            now.dedup();
            (now, passed)
        };
        if now.is_empty() || self.told_areas == (now.clone(), passed.clone()) {
            return;
        }
        let Some(t) = crate::sensor::world_tables() else { return };
        let Some((world, _, group)) = self.activity.and_then(|a| t.activity(a.0)) else { return };
        let groups = |sets: &[i32]| sets.iter().flat_map(|s| t.rows(world, *s, group)).map(|r| r.key.group).collect::<std::collections::HashSet<u32>>();
        w.lock().unwrap().areas_change(groups(&now), groups(&passed));
        info!("activity host: the players are in slice sets {now:?} and past {passed:?}");
        self.told_areas = (now, passed);
    }

    /// Take back what the scripts did to a row (after a wipe). An object they made is gone, one that only moved is where
    /// it was; an objective keeps what it shows until the phase says otherwise, as after the live host's wipes.
    fn reset_row(&mut self, k: crate::sensor::RowKey) {
        use crate::sensor::kind;
        match k.kind {
            kind::SQUAD => {
                let s = self.squad(k);
                if s.generation > 0 {
                    (s.generation, s.none) = (s.generation + 1, Some(crate::squads::NoBodies::Removed));
                }
                (s.objective, s.task, s.counts) = (crate::squads::only_objective(k.group), None, None);
                self.send_squad(k);
                for (m, _) in crate::squads::members(k) {
                    self.reset_row(m);
                }
            }
            kind::ACTOR => {
                if self.members.get(&k).is_some_and(|m| m.up) {
                    self.member_command(k, crate::script::MemberOp::Away(false));
                }
            }
            kind::OBJECT => {
                let Some(o) = self.objects.get_mut(&k) else { return };
                *o = if o.present {
                    crate::sensor::ObjectState { incarnation: o.incarnation + 1, ..Default::default() }
                } else {
                    let device = o.device.map(|d| crate::sensor::Device { moves: d.moves + 1, snaps: d.snaps + 1, position: 0.0, powered: d.powered + i64::from(d.powered > 0), power: 1.0 });
                    crate::sensor::ObjectState { incarnation: o.incarnation, device, ..Default::default() }
                };
                let v = crate::sensor::object_value(o);
                if let Some(t) = self.rows.as_mut() {
                    t.set_value(k, v);
                }
            }
            kind::DEVICE => {
                if self.devices.contains_key(&k) {
                    self.move_device(k, 0.0, true);
                }
            }
            kind::SEQUENCE => {
                let Some(s) = self.sequences.get_mut(&k) else { return };
                s.stop();
                let v = s.value();
                if let Some(t) = self.rows.as_mut() {
                    t.set_value(k, v);
                }
            }
            kind::TRIGGER_GROUP => {
                let volume = self.script.as_ref().and_then(|w| w.lock().unwrap().volumes.get(&k).copied());
                if let (Some(v), Some(t)) = (volume, self.rows.as_mut()) {
                    t.set_value(k, crate::sensor::trigger_group_value(v, false));
                }
            }
            kind::CINEMATIC => {
                if let Some(t) = self.rows.as_mut() {
                    t.play_cinematic(k, false, std::time::Instant::now());
                }
            }
            _ => {}
        }
    }

    /// Give a player trigger a new arming: it reports once more, when somebody is in it.
    fn rearm(&mut self, k: crate::sensor::RowKey) -> bool {
        self.named_rows.remove(&k);
        self.arming = self.arming.wrapping_add(0x0101).max(1);
        let armed = Value::Struct(vec![Some(Value::Bool(true)), Some(Value::Int(self.arming as i64))]);
        self.rows.as_mut().is_some_and(|t| t.set_value(k, armed))
    }

    fn play_script_cinematic(&mut self, k: crate::sensor::RowKey) -> bool {
        // the mission's first phase starts it, once the player is ready: here that is after the opening, where it has played
        if let (true, Some(w)) = (self.opened_with.remove(&k), &self.script) {
            w.lock().unwrap().cinematics_done.insert(k);
            return true;
        }
        let plays = self.rows.as_mut().is_some_and(|t| t.play_cinematic(k, true, std::time::Instant::now()));
        if plays {
            self.script_cinematic = Some(k);
        }
        plays
    }

    /// The cinematics of the set the instance starts in, where that is a mission's opening (`Scenario::mission_start`).
    fn opening_cinematics(&self) -> Vec<crate::sensor::RowKey> {
        let set = instances().lock().unwrap().get(&self.instance).map(|i| i.start_region());
        let (Some(set), Some(sc)) = (set, self.activity.and_then(|(i, _)| scenario_for(i))) else { return Vec::new() };
        if self.kind == INSTANCE_PUBLIC || start_slice().is_some() || sc.public_regions.contains(&set) {
            return Vec::new();
        }
        sc.cinematics_of(set)
    }

    /// The client's slice set now, as it reports it.
    fn slice_set(&self) -> Option<i32> {
        let all = instances().lock().unwrap();
        let inst = all.get(&self.instance)?;
        Some(inst.slice_sets.get(&self.connection).map_or(inst.start_region(), |s| s.regions[0] as i32))
    }

    /// A cinematic whose row the client's slice set does not have: the group is moved to the set that has it, and it
    /// plays when the client is there (`cinematic_when_there`).
    fn go_to_cinematic(&mut self, k: crate::sensor::RowKey) {
        if self.rows.as_ref().is_none_or(|t| t.knows(&k)) {
            return;
        }
        let set = (|| {
            let t = crate::sensor::world_tables()?;
            let (world, _, group) = t.activity(self.activity?.0)?;
            t.slice_set_with(world, group, k, self.slice_set()?)
        })();
        let Some(set) = set else {
            warn!("activity host: cinematic {:08X}/6/{} is in no slice set of this world", k.group, k.index);
            return;
        };
        info!("activity host: cinematic {:08X}/6/{} is in slice set {set}; teleport request (1)", k.group, k.index);
        self.left_for_cinematic = self.slice_set();
        self.cinematic_there = Some((k, set));
        self.move_group(set);
    }

    fn move_group(&self, set: i32) {
        if let Some(inst) = instances().lock().unwrap().get_mut(&self.instance) {
            inst.teleport = Some((1, set as i64));
            inst.push_membership(0);
        }
    }

    /// A cinematic in a set of its own is over: back to where the mission goes on, unless it is complete.
    fn back_from_cinematic(&mut self) {
        if let Some(set) = self.left_for_cinematic.take().filter(|_| !self.completed) {
            info!("activity host: the cinematic is over; teleport request (1) back to {set}");
            self.move_group(set);
        }
    }

    fn cinematic_when_there(&mut self) {
        let Some((k, set)) = self.cinematic_there else { return };
        if self.slice_set() == Some(set) && self.play_script_cinematic(k) {
            self.cinematic_there = None;
        }
    }

    /// Announce an item that lies in the world for the player, if the character is still owed it. The client makes it
    /// only while the player is in the bubble the announcement names: the one it is in now.
    fn offer_loot(&mut self, offer: &crate::loot::Offer) {
        let Some(id) = crate::loot::owe(offer) else {
            info!("activity host: {}: the character has had it", offer.source);
            return;
        };
        let Some(bubble) = self.slice_set().map(|set| set >> 3 & 0x3F) else { return };
        info!("activity host: {} at {:?}, bubble {bubble}, record {id:#x}", offer.source, offer.position);
        self.outbox.push((CLIENT_INCIDENT, crate::loot::announcement(id, offer, self.instance, bubble)));
    }

    /// A named member with a row of its own (members.rs).
    fn member_command(&mut self, k: crate::sensor::RowKey, op: crate::script::MemberOp) {
        use crate::members::{Member, CARRIED};
        use crate::squads::NoBodies;
        use crate::script::MemberOp;
        let of = crate::squads::member(k);
        match op {
            MemberOp::Place | MemberOp::Away(_) => {
                // the squads the last body still had go on without it
                self.let_go(k, "its carrier is placed anew or put away");
                let m = self.members.entry(k).or_default();
                match op {
                    MemberOp::Away(killed) => m.put_away(killed),
                    _ => m.place(),
                }
                let m_up = m.up;
                info!("activity host: member {:08X}/2/{}: {}, generation {}", k.group, k.index, if m.up { "placed" } else { "put away" }, m.generation);
                // Its squad asks for nobody in its cell. A squad of which nothing else is placed goes out with a
                // generation and no bodies, as the live host's did.
                if let Some((squad, cell)) = of {
                    let s = self.squad(squad);
                    s.own |= 1 << cell;
                    if s.generation == 0 || matches!(s.none, Some(NoBodies::Removed | NoBodies::Killed)) && m_up {
                        (s.generation, s.none) = (s.generation.max(1), Some(NoBodies::NotPlaced));
                    }
                    self.send_squad(squad);
                }
            }
            MemberOp::Execute(orders) => {
                info!("activity host: member {:08X}/2/{}: {} orders: {orders:?}", k.group, k.index, orders.len());
                self.members.entry(k).or_default().execute(orders);
            }
            MemberOp::Drop(squad) => {
                let stands = |m: &Member| m.up && self.member_senses.get(&k).and_then(|s| s.alive(m)) != Some(false);
                if !self.members.get(&k).is_some_and(stands) {
                    // (given to a carrier that is gone, the client would count them dead: `00104070`)
                    info!("activity host: squad {:08X}/1/{} comes without its carrier, which is gone", squad.group, squad.index);
                    self.not_dropping(k);
                    return;
                }
                self.members.entry(k).or_default().drop_squad(squad);
                info!("activity host: member {:08X}/2/{} lets squad {} go (drop {})", k.group, k.index, squad.index, self.members[&k].drop_id);
                self.drops.insert(k, std::time::Instant::now());
                self.squad(squad).mode = CARRIED;
                self.send_squad(squad);
                for (o, _) in crate::squads::members(squad) {
                    if self.members.get_mut(&o).filter(|m| m.up).map(|m: &mut Member| m.mode = CARRIED).is_some() {
                        self.send_member(o);
                    }
                }
            }
        }
        self.send_member(k);
    }

    fn send_member(&mut self, k: crate::sensor::RowKey) {
        let (Some(m), Some(t)) = (self.members.get(&k), self.rows.as_mut()) else { return };
        if !t.set_value(k, m.value()) {
            info!("activity host: member {:08X}/2/{} is kept until its slice set loads", k.group, k.index);
        }
    }

    /// The scripts hear that a carrier has finished, unless they have asked it for more.
    fn not_dropping(&self, carrier: crate::sensor::RowKey) {
        use crate::script::{Command, MemberOp};
        let Some(w) = &self.script else { return };
        let mut w = w.lock().unwrap();
        if !w.commands.iter().any(|c| matches!(c, Command::Member(m, MemberOp::Drop(_)) if *m == carrier)) {
            w.dropping.remove(&carrier);
        }
    }

    /// A carrier's drop is over: whoever of its squads is not there yet comes without it.
    fn let_go(&mut self, carrier: crate::sensor::RowKey, why: &str) {
        use crate::members::{CARRIED, LET_GO};
        self.drops.remove(&carrier);
        let Some(m) = self.members.get_mut(&carrier) else { return };
        let squads = std::mem::take(&mut m.drops);
        for k in squads {
            info!("activity host: squad {:08X}/1/{} is let go: {why}", k.group, k.index);
            // (placed or brought back by itself meanwhile: it has no carrier any more)
            if self.squad(k).mode == CARRIED {
                self.squad(k).mode = LET_GO;
                self.send_squad(k);
            }
            for (o, _) in crate::squads::members(k) {
                if let Some(m) = self.members.get_mut(&o).filter(|m| m.mode == CARRIED) {
                    m.mode = LET_GO;
                    self.send_member(o);
                }
            }
        }
    }

    /// How many of a squad are alive: its bodies less its dead, and the members with rows of their own that stand. None
    /// while the client has not said it of all of them.
    fn squad_alive(&self, k: crate::sensor::RowKey) -> Option<i64> {
        let s = self.squads.get(&k)?;
        let cells = crate::squads::cells(k).unwrap_or(0);
        let bodies = match s.wanted(cells).iter().all(|n| *n == 0) {
            true => 0,
            false => self.squad_life.get(&k)?.of(s, cells)?,
        };
        crate::squads::members(k).iter().filter_map(|(m, _)| Some((m, self.members.get(m)?))).try_fold(bodies, |n, (k, m)| {
            let alive = if m.up { self.member_senses.get(k)?.alive(m)? } else { false };
            Some(n + alive as i64)
        })
    }

    /// What the scripts have made of a squad: at first not placed, on its group's own objective.
    fn squad(&mut self, k: crate::sensor::RowKey) -> &mut crate::squads::Squad {
        self.squads.entry(k).or_insert_with(|| crate::squads::Squad { objective: crate::squads::only_objective(k.group), ..Default::default() })
    }

    /// Send a placed squad's row, and its objective's the first time a squad needs it.
    fn send_squad(&mut self, k: crate::sensor::RowKey) {
        let s = self.squad(k).clone();
        if s.generation == 0 {
            return;
        }
        let Some(cells) = crate::squads::cells(k) else {
            warn!("activity host: squad {:08X}/1/{} has no definition in the packages; not placed", k.group, k.index);
            return;
        };
        let Some(t) = self.rows.as_mut() else { return };
        if let Some(o) = s.objective.filter(|o| !t.has_value(o)) {
            t.set_value(o, crate::squads::objective_row());
        }
        let ok = t.set_value(k, s.value(cells));
        info!(
            "activity host: squad {:08X}/1/{} placed: generation {}, bodies {:?}, objective {}, task {}{}",
            k.group,
            k.index,
            s.generation,
            s.wanted(cells),
            s.objective.map_or("none".into(), |o| o.index.to_string()),
            s.task.map_or("none".into(), |t| t.0.to_string()),
            if ok { "" } else { " (kept until its slice set loads)" }
        );
    }

    /// The Tower's vendors and civilians (tower.rs), as the parts of it they are in load.
    fn people_the_tower(&mut self) {
        let tower = self.activity.and_then(|(i, _)| scenario_for(i)).is_some_and(|s| crate::tower::is_tower(&s.name));
        let Some(t) = self.rows.as_ref().filter(|_| tower) else { return };
        let time = crate::invest::server_time();
        for k in t.unset(crate::sensor::kind::SQUAD, &t.groups().into_iter().collect()) {
            let s = self.squad(k);
            if crate::tower::is_there(k, time) {
                (s.generation, s.mode) = (1, crate::members::PLACED);
                s.objective = crate::tower::round(k);
                s.task = s.objective.and_then(|o| crate::squads::task_at(o, 0));
                self.send_squad(k);
            }
        }
    }

    /// The scripts' squads that are not placed go out as such, as the live host's did: left at the
    /// client's default, some areas' squads spawn without anyone placing them.
    fn declare_squads(&mut self) {
        self.people_the_tower();
        let Some(t) = self.rows.as_mut() else { return };
        let unset = t.unset(crate::sensor::kind::SQUAD, &self.script_groups);
        for &k in &unset {
            let s = crate::squads::Squad { objective: crate::squads::only_objective(k.group), ..Default::default() };
            t.set_value(k, s.value(crate::squads::cells(k).unwrap_or(0)));
        }
        if !unset.is_empty() {
            info!("activity host: {} squads of the scripts' groups go out as not placed", unset.len());
        }
    }

    /// What the client's senses say of the scripts' monitors, used objects and named squad members.
    fn script_senses(&mut self, data: &[u8]) {
        use crate::script::{Command, MemberOp};
        use crate::sensor::kind;
        let Some(w) = self.script.clone() else { return };
        let Some(sense) = crate::sensor::parse_sense(data) else { return };
        for (k, image) in sense.entries {
            let Some(image) = image else { continue };
            match k.kind {
                kind::PLAYER_MONITOR => {
                    if let Some(m) = crate::sensor::monitor_sense(&image) {
                        let mut w = w.lock().unwrap();
                        if m.0 {
                            w.entered.insert(k);
                        }
                        if w.monitors.insert(k, m) != Some(m) {
                            info!("activity host: monitor {:08X}/28/{}: {} inside", k.group, k.index, m.1);
                        }
                    }
                }
                kind::OBJECT => {
                    if let Some((incarnation, alive)) = crate::sensor::object_alive(&image) {
                        let mut w = w.lock().unwrap();
                        // of the object the scripts made last, and nothing they have asked for since
                        let pending = w.commands.iter().any(|c| matches!(c, crate::script::Command::Object(o, _) if *o == k));
                        if !pending && self.objects.get(&k).is_some_and(|o| o.present && o.incarnation == incarnation) && w.objects_alive.insert(k, alive) != Some(alive) {
                            info!("activity host: object {:08X}/4/{}: {}", k.group, k.index, if alive { "alive" } else { "gone" });
                        }
                    }
                    let held = crate::sensor::object_held(&image);
                    let mut world = w.lock().unwrap();
                    if if held { world.held.insert(k) } else { world.held.remove(&k) } {
                        info!("activity host: object {:08X}/4/{} {}", k.group, k.index, if held { "picked up" } else { "let go" });
                    }
                    drop(world);
                    if crate::sensor::object_used(&image) && w.lock().unwrap().used.insert(k) {
                        info!("activity host: object {:08X}/4/{} used", k.group, k.index);
                    }
                }
                kind::SQUAD => {
                    let tally = self.squad_tally.entry(k).or_default();
                    tally.sense(&image);
                    let Some(s) = self.squads.get(&k) else { continue };
                    let mut w = w.lock().unwrap();
                    // a placement the host has not taken up yet: this sense is of the squad before it
                    if w.commands.iter().any(|c| matches!(c, crate::script::Command::Place(p) | crate::script::Command::Respawn(p) if *p == k)) {
                        continue;
                    }
                    let cells = crate::squads::cells(k).unwrap_or(0);
                    for (member, cell) in crate::squads::members(k).into_iter().filter(|(m, _)| !self.members.contains_key(m)) {
                        match tally.cell_alive(s, cells, cell) {
                            Some(alive) => w.members_alive.insert(member, alive),
                            None => w.members_alive.remove(&member),
                        };
                    }
                }
                kind::ACTOR => {
                    let of = self.member_senses.entry(k).or_default();
                    let before = *of;
                    of.sense(&image);
                    let sensed = *of;
                    let Some(m) = self.members.get(&k) else { continue };
                    if sensed != (crate::members::Sense { health: sensed.health, ..before }) {
                        info!("activity host: member {:08X}/2/{}: {sensed:?}", k.group, k.index);
                    }
                    // a sense of the body before the one the scripts just asked for
                    let mut w = w.lock().unwrap();
                    if w.commands.iter().any(|c| matches!(c, Command::Member(m, MemberOp::Place | MemberOp::Away(_)) if *m == k)) {
                        continue;
                    }
                    let Some(alive) = sensed.alive(m) else { continue };
                    w.members_alive.insert(k, alive);
                    w.member_health.insert(k, if alive { sensed.health() } else { 0.0 });
                    let (cookie, length) = m.script();
                    if !w.commands.iter().any(|c| matches!(c, Command::Member(m, MemberOp::Execute(_)) if *m == k)) {
                        w.member_busy.insert(k, alive && length > 0 && (sensed.cookie != cookie || sensed.order < length));
                    }
                    if let Some((squad, _)) = crate::squads::member(k) {
                        let now = w.now();
                        w.report_squad(squad, self.squad_alive(squad), now);
                    }
                    let done = self.drops.contains_key(&k) && sensed.drop_done(m) && !w.commands.iter().any(|c| matches!(c, Command::Member(m, MemberOp::Drop(_)) if *m == k));
                    drop(w);
                    if done {
                        self.not_dropping(k);
                        self.let_go(k, if alive { "the drop is done" } else { "its carrier is gone" });
                    }
                }
                _ => {}
            }
        }
    }

    pub fn sensor_tick(&mut self) -> Vec<(u32, Vec<u8>)> {
        self.read_inbox();
        self.script_tick();
        self.wipe_tick();
        self.cinematic_when_there();
        let late: Vec<_> = self.drops.iter().filter(|(_, t)| t.elapsed() > DROP_LIMIT).map(|(k, _)| *k).collect();
        for k in late {
            self.not_dropping(k);
            self.let_go(k, "the client has not finished the drop");
        }
        // Live, a played activity's lifetime went from results (6) to ended (7) 30 to 31 s later, which is the
        // scripts' end_game(30); 7 opens the post-game screens (docs/activity-host-sensors.md).
        if self.ends_at.is_some_and(|t| std::time::Instant::now() >= t) {
            self.ends_at = None;
            if let Some(t) = self.rows.as_mut() {
                t.set_lifetime(crate::sensor::lifetime::ENDED);
            }
            info!("activity host: the activity has ended");
        }
        if let (Some(since), Some(after)) = (self.live_since, complete_after()) {
            if !self.completed && self.kind != INSTANCE_PUBLIC && since.elapsed() >= after {
                info!("activity host: D1B_COMPLETE_AFTER: completing {:.0} s after going active (research)", after.as_secs_f32());
                self.complete();
                // (its scripts end a mission with end_game(30); 8 has ended one that is only its cinematics)
                self.ends_at = self.script.is_some().then(|| std::time::Instant::now() + std::time::Duration::from_secs(10));
            }
        }
        let frame = self.rows.as_mut().and_then(|t| t.tick(std::time::Instant::now()));
        let mut out = std::mem::take(&mut self.outbox);
        out.extend(frame.map(|f| (crate::sensor::HOST_SENSOR_AUTH_UPDATE, f)));
        out
    }

    /// The client copies the scoreboard to its rewards screen only until the lifetime is at ended.
    fn send_scoreboard(&mut self) {
        let (Some(t), Some(c)) = (self.rows.as_mut(), self.character) else { return };
        if t.set_scoreboard(crate::scoreboard::value(&[(c, self.score)])) {
            info!("activity host: scoreboard: {:?}", self.score);
        }
    }

    /// The activity completed: the lifetime goes to results and the player is paid. This is
    /// where the scripts' completion will land. Not yet sent: the live host's message 18 with
    /// incidents 965/3235/2937/2009/614 and the 0x80800595 body (docs/activity-host-sensors.md).
    ///
    /// Only the mission host completes: a patrol's player is in two instances, the private
    /// mission host and the region's public one (`mission_host_of`), each with its own lifetime,
    /// and the activity (and its rewards) is the private one's.
    fn complete(&mut self) {
        if self.completed || self.kind == INSTANCE_PUBLIC {
            return;
        }
        self.completed = true;
        self.send_scoreboard();
        if let Some(t) = self.rows.as_mut() {
            t.set_lifetime(crate::sensor::lifetime::RESULTS);
        }
        let Some((activity, _)) = self.activity else { return };
        let granted = crate::rewards::activity_event(crate::rewards::ActivityEvent::Completed { activity });
        info!("activity host: activity {activity} completed; rewards {}", if granted.is_some() { "granted" } else { "none" });
    }

    /// Play the next of the start slice set's cinematics, stopping the one before.
    fn next_cinematic(&mut self) {
        let now = std::time::Instant::now();
        let Some(t) = self.rows.as_mut() else { return };
        if let Some(k) = self.playing.take() {
            t.play_cinematic(k, false, now);
        }
        if self.cinematics.is_empty() {
            self.leave_phase_start();
            return;
        }
        let k = self.cinematics.remove(0);
        if t.play_cinematic(k, true, now) {
            self.playing = Some(k);
            self.opened_with.insert(k);
        }
    }

    /// The phase set's cinematics have played: ask the group to move to the bubble's base set,
    /// where the mission plays (the prologue: 113 -> 112).
    fn leave_phase_start(&mut self) {
        // An activity without a mission is its cinematics (the reveal of the Traveler, the Speaker): it is over. Live its
        // lifetime went to results and in the same tick to 8.
        if self.script.is_none() {
            self.complete();
            if let Some(t) = self.rows.as_mut() {
                t.set_lifetime(crate::sensor::lifetime::ENDED_CINEMATIC);
            }
            info!("activity host: the cinematic activity has ended");
            return;
        }
        let mut all = instances().lock().unwrap();
        let Some(inst) = all.get_mut(&self.instance) else { return };
        let target = (inst.start_region() & !7) as i64;
        info!("activity host: the start slice set's cinematics have played; teleport request (1) to region {target}");
        inst.teleport = Some((1, target));
        inst.push_membership(0);
    }

    /// The client, in slice set `from`, reports loading `regions` (slice sets): add their bundles' rows to the table.
    fn declare_regions(&mut self, regions: &[i32], from: i32) {
        let (Some((index, _)), Some(table), Some(t)) = (self.activity, self.rows.as_mut(), crate::sensor::world_tables()) else { return };
        let Some((world, _, group)) = t.activity(index) else { return };
        let mine = ours(self.kind, t, world, group);
        for &r in regions {
            let now = std::time::Instant::now();
            let rows: Vec<_> = t.rows(world, r, group).into_iter().filter(|d| mine(&d.key)).collect();
            let added = table.declare(&rows, now);
            if added == 0 {
                // back in a slice set it had left: it binds that set's rows afresh, but not those of the one it is in
                let here: std::collections::BTreeSet<_> = t.rows(world, from, group).into_iter().map(|d| d.key).collect();
                let again: Vec<_> = rows.iter().map(|d| d.key).filter(|k| !here.contains(k)).collect();
                table.await_binding(&again, now);
                info!("activity host: the client loads slice set {r} of {world} again: {} rows", again.len());
            } else {
                info!("activity host: the client loads slice set {r} of {world}: {added} rows added");
            }
        }
        self.declare_squads();
    }

    /// The row table for the activity's start: every row its world declares at the start slice
    /// set, the lifetime at pregame. The mission's scripts drive the others
    /// (docs/activity-host-sensors.md).
    fn start_rows(&mut self) {
        let Some((index, _)) = self.activity else { return };
        let Some(t) = crate::sensor::world_tables() else { return };
        let Some((world, table_start, group)) = t.activity(index) else {
            warn!("activity host: activity {index} is not in the world tables; no sensor rows");
            return;
        };
        if self.kind != INSTANCE_PUBLIC {
            crate::rewards::activity_started(index);
        }
        // The slice set this instance actually starts the client in: the rows the client binds
        // are that set's bundles. (Scenario::mission_start; the tables' start is where Bungie's host started.)
        let start = instances().lock().unwrap().get(&self.instance).map_or(table_start, |i| i.start_region());
        if start != table_start {
            info!("activity host: rows for slice set {start}, where this instance starts (the tables' start is {table_start})");
        }
        let mine = ours(self.kind, t, world, group);
        let mut declared: Vec<_> = t.rows(world, start, group).into_iter().filter(|d| mine(&d.key)).collect();
        // Research input: D1B_SENSOR_CLIENTS=<file> replaces the derived list with the client's own
        // (lines `GROUP KIND INDEX HAS_A HAS_B`, as d1-native's D1_TRACE_PENDING_ALL lists them).
        if let Some(path) = std::env::var_os("D1B_SENSOR_CLIENTS") {
            match std::fs::read_to_string(&path) {
                Ok(text) => {
                    declared = text
                        .lines()
                        .filter_map(|l| {
                            let p: Vec<&str> = l.split_whitespace().collect();
                            let group = u32::from_str_radix(p.first()?.trim_start_matches("0x"), 16).ok()?;
                            Some(crate::sensor::Declared {
                                key: crate::sensor::RowKey { group, kind: p.get(1)?.parse().ok()?, index: p.get(2)?.parse().ok()? },
                                has_a: *p.get(3)? == "1",
                                has_b: *p.get(4)? == "1",
                            })
                        })
                        .collect();
                    info!("activity host: {} sensor clients from {}", declared.len(), std::path::Path::new(&path).display());
                }
                Err(e) => warn!("activity host: D1B_SENSOR_CLIENTS: {e}"),
            }
        }
        // world generation: +0x1D of the client's world, from its clock object (+0x5010); 0 for
        // the first world (D1 Reimagined's client reads), not yet read from our runtime
        let mut table = crate::sensor::RowTable::new(0, &declared, group);
        if let (Some(machine), Some(bubbles)) = (self.machine.clone(), t.bubbles(world)) {
            table.grant(machine, bubbles);
        } else {
            warn!("activity host: no machine id or bubble count for the authority grant; the client will not apply rows");
        }
        if !table.set_lifetime(crate::sensor::lifetime::PREGAME) {
            warn!("activity host: {world} has no lifetime row in group {group:#010x}");
        }
        info!(
            "activity host: sensor rows for {world} slice set {start}: {} declared, {} written, {} at their default (no established layout)",
            declared.len(),
            table.written_rows(),
            table.held().len()
        );
        self.rows = Some(table);
        self.start_scripts(world);
    }

    /// Host startup request (activity host manager request kind 3), after the kind byte:
    /// a bitstream starting u16, u16 activity index (+0x8000), u16 insertion point (+0x8000),
    /// u8 instance kind (1 private, 2 public).
    pub fn on_startup(&mut self, p: &[u8]) {
        // two length-prefixed blobs: u16 BE length @0 + data @2 (8 bytes: ?, activity index,
        // insertion point, ...), u16 BE length @0x202 + data (~1600 bytes, not yet decoded)
        for at in [0usize, 0x202] {
            if let Some(l) = p.get(at..at + 2).map(|b| u16::from_be_bytes([b[0], b[1]]) as usize) {
                let d = p.get(at + 2..(at + 2 + l).min(p.len())).unwrap_or(&[]);
                info!("activity host: startup blob @{at:#x} ({l} bytes): {}", crate::pb::hex(&d[..d.len().min(64)]));
            }
        }
        if p.len() >= 9 {
            let index = u16::from_be_bytes([p[4], p[5]]) as i32 - 0x8000;
            let insertion = u16::from_be_bytes([p[6], p[7]]) as i32 - 0x8000;
            let name = scenario_for(index).map(|s| s.name).unwrap_or_default();
            info!("activity host: startup for activity index {index} ({name}, hash {:#010x}), insertion point {insertion}",
                  activity_hash(index).unwrap_or(0));
            self.activity = Some((index, insertion));
            self.kind = p[8];
            info!("activity host: instance kind {}", self.kind);
        }
    }

    /// The host startup was answered with instance id `id`: create the instance.
    pub fn register(&mut self, id: u64) {
        self.instance = id;
        if let Some(a) = self.activity {
            instances().lock().unwrap().insert(id, Instance { activity: a, kind: self.kind, members: Vec::new(), sessions: Vec::new(), public_region: None, slice_sets: Default::default(), teleport: None, way: Vec::new(), wipe: Default::default(), inbox: Default::default() });
        }
    }

    /// A message for instance `target` arrived on this connection (a member's activity client
    /// connects and joins without a startup of its own).
    pub fn bind(&mut self, target: u64, push: &Push) {
        if self.push.is_none() {
            self.push = Some(push.clone());
        }
        if self.instance == 0 || self.activity.is_none() {
            if let Some(inst) = instances().lock().unwrap().get(&target) {
                self.instance = target;
                self.activity = Some(inst.activity);
                self.kind = inst.kind;
                info!("activity host: connection joins instance {target:#x} (activity {:?})", inst.activity);
            }
        }
    }

    /// The instance this connection talks to (0 before a startup or a bound message).
    pub fn instance_id(&self) -> u64 {
        self.instance
    }

    /// Handle one client message; returns host messages to send back (type, data).
    pub fn on_client(&mut self, m: &ClientMessage) -> Vec<(u32, Vec<u8>)> {
        if std::env::var_os("D1B_LOG_AH").is_some() {
            info!("activity host: client message {} ({} bytes): {}", m.ty, m.data.len(), crate::pb::hex(&m.data[..m.data.len().min(48)]));
        }
        match m.ty {
            CLIENT_JOIN_REQUEST => {
                let identity = join_identity(m.data);
                info!("activity host: join request {}", invest::show(&identity));
                self.joined = true;
                if self.rows.is_none() {
                    let player = match &identity {
                        Value::Struct(f) => f.get(2).cloned().flatten(),
                        _ => None,
                    };
                    self.machine = player.as_ref().and_then(machine_of);
                    if self.kind == INSTANCE_PUBLIC {
                        let mut all = instances().lock().unwrap();
                        let region = mission_host_of(&all, self.instance, self.activity.map_or(-1, |a| a.0), &self.machine)
                            .and_then(|m| Some(heading_for(all.get(&m)?, &self.machine)));
                        if let (Some(region), Some(inst)) = (region, all.get_mut(&self.instance)) {
                            inst.public_region.get_or_insert(region);
                        }
                    }
                    self.start_rows();
                    // identity {machine[8], player[8], account, character @+0x18, fireteam}
                    let character = match &player {
                        Some(Value::Struct(p)) => p.get(3).cloned().flatten().map(|v| v.int() as u64),
                        _ => None,
                    };
                    self.character = character;
                    if let (Some(t), Some(c)) = (self.rows.as_mut(), character) {
                        if !t.set_player(c) {
                            warn!("activity host: the world has no mission player bundle");
                        }
                    }
                }
                let player = match &identity {
                    Value::Struct(f) => f.get(2).cloned().flatten().map(|id| Player {
                        identity: id,
                        properties: f.get(3).cloned().flatten(),
                    }),
                    _ => None,
                };
                // add the player to the instance; everyone already there gets the new membership
                let players: Vec<Player> = {
                    let mut all = instances().lock().unwrap();
                    match (all.contains_key(&self.instance), player.clone(), self.push.clone()) {
                        (true, Some(mut p), Some(push)) => {
                            inherit_fireteam(&all, &mut p);
                            let inst = all.get_mut(&self.instance).expect("checked above");
                            inst.members.retain(|(c, _, _)| *c != self.connection);
                            // a slot reserved for this machine is taken over in place
                            let machine = machine_of(&p.identity);
                            match inst.members.iter_mut().find(|(c, q, _)| *c == 0 && machine_of(&q.identity) == machine) {
                                Some(slot) => *slot = (self.connection, p, Some(push)),
                                None => inst.members.push((self.connection, p, Some(push))),
                            }
                            let players: Vec<Player> = inst.members.iter().map(|(_, p, _)| p.clone()).collect();
                            let m = inst.membership();
                            for (c, _, push) in &inst.members {
                                if *c != self.connection {
                                    if let Some(push) = push {
                                        let _ = push.send((HOST_MEMBERSHIP, m.clone()));
                                    }
                                }
                            }
                            info!("activity host: instance {:#x} now has {} players", self.instance, players.len());
                            let activity = inst.activity;
                            let me = self.instance;
                            let this_machine = machine.clone();
                            // a player joining another instance of the activity its mission host runs:
                            // that is the public host of the region that player is heading for
                            let private = mission_host_of(&all, me, activity.0, &this_machine);
                            let hosted = all.get(&me).and_then(|i| i.public_region);
                            if let Some(pid) = private {
                                if let Some(pi) = all.get_mut(&pid) {
                                    let region = hosted.unwrap_or_else(|| heading_for(pi, &this_machine));
                                    if !pi.sessions.iter().any(|r| r.region == region) {
                                        pi.sessions.push(RegionSession { data: Vec::new(), host: 0, region });
                                    }
                                    let r = pi.sessions.iter_mut().find(|r| r.region == region).expect("just added");
                                    if r.host != me {
                                        r.host = me;
                                        info!("activity host: instance {pid:#x}: region {region} public host {me:#x}");
                                        pi.push_membership(0);
                                    }
                                }
                            }
                            players
                        }
                        _ => player.into_iter().collect(),
                    }
                };
                vec![
                    (HOST_JOIN_RESULT, join_result(&identity)),
                    (HOST_ENTITY_INDICES, {
                        let all = instances().lock().unwrap();
                        let slot = all
                            .get(&self.instance)
                            .and_then(|i| i.members.iter().position(|(c, _, _)| *c == self.connection))
                            .unwrap_or(0);
                        info!("activity host: instance {:#x}: entity indices for slot {slot}", self.instance);
                        entity_indices(slot)
                    }),
                    (HOST_MEMBERSHIP, {
                        let all = instances().lock().unwrap();
                        let inst = all.get(&self.instance);
                        match inst {
                            Some(i) => i.membership(),
                            None => {
                                let start = start_region(self.kind, self.activity.map_or(-1, |a| a.0)) as i64;
                                membership_with(&players, &[], &region_entries(&vec![None; players.len()], start), &[], None, (0, 0))
                            }
                        }
                    }),
                    (HOST_INSTANCE, self.instance()),
                ]
                .into_iter()
                .chain(world_globals())
                .chain(claim_abandoned())
                .collect()
            }
            crate::sensor::CLIENT_SENSOR_SENSE_UPDATE => {
                if !self.logged_squad_sense {
                    if let Some(s) = crate::sensor::parse_sense(m.data) {
                        if let Some((k, v)) = s.entries.iter().find(|(k, _)| k.kind == crate::sensor::kind::SQUAD) {
                            self.logged_squad_sense = true;
                            info!("activity host: first squad sense {:08X}/1/{}: {}", k.group, k.index, v.as_ref().map_or("no image".to_string(), crate::invest::show));
                        }
                    }
                }
                self.script_senses(m.data);
                for (k, sense) in crate::sensor::squad_senses(m.data) {
                    let life = self.squad_life.entry(k).or_default();
                    let before = *life;
                    life.sense(sense);
                    if *life != before {
                        info!("activity host: squad {:08X}/1/{}: {sense:?}", k.group, k.index);
                    }
                    let in_area = life.in_area();
                    let (Some(w), Some(s)) = (&self.script, self.squads.get(&k)) else { continue };
                    let mut w = w.lock().unwrap();
                    // a placement the host has not taken up yet: this sense is of the squad before it
                    if w.commands.iter().any(|c| matches!(c, crate::script::Command::Place(p) | crate::script::Command::Respawn(p) | crate::script::Command::SquadAway(p, _) if *p == k)) {
                        continue;
                    }
                    let now = w.now();
                    // (a squad put away is reported once by `remove` or `kill` itself: a wait on it stands)
                    if s.none.is_none_or(|n| n == crate::squads::NoBodies::NotPlaced) {
                        w.report_squad(k, self.squad_alive(k), now);
                    }
                    match in_area {
                        Some(n) => w.squad_in_area.insert(k, n),
                        None => w.squad_in_area.remove(&k),
                    };
                }
                let own = self.opening_cinematics();
                if let Some(t) = self.rows.as_mut() {
                    if t.on_sense(m.data) {
                        // stand-in for the scripts' all_players_are_ready(): go live
                        if t.set_lifetime(crate::sensor::lifetime::ACTIVE) {
                            self.live_since.get_or_insert_with(std::time::Instant::now);
                            if !own.is_empty() {
                                self.cinematics = t.cinematics().into_iter().filter(|k| own.contains(k)).collect();
                                info!("activity host: the mission opens with {} cinematics", self.cinematics.len());
                                self.next_cinematic();
                            }
                        }
                    }
                }
                Vec::new()
            }
            CLIENT_AUTHORITATIVE_DATA_UPDATE => {
                let mut all = instances().lock().unwrap();
                let report = slice_set_report(m.data);
                let mut moved = false;
                let mut loading: Vec<i32> = Vec::new();
                let mut from = -1;
                if let Some(inst) = all.get_mut(&self.instance) {
                    if let Some(state) = report.wipe {
                        info!("activity host: instance {:#x}: connection {} is at {state} in the wipe", self.instance, self.connection);
                        inst.wipe.client(self.connection, state);
                    }
                    if report != SliceSetReport::default() {
                        let start = SliceSets::start(inst.start_region() as i64);
                        let old = inst.slice_sets.get(&self.connection).copied().unwrap_or(start);
                        let new = old.apply(&report);
                        from = old.regions[0] as i32;
                        for r in new.regions {
                            // A machine tells all its hosts of its slice sets. A public instance is the host of its own
                            // bubble alone: the rows of the others are the mission host's, and sent from here too, idle,
                            // they put away what its scripts have made.
                            let ours = inst.kind != INSTANCE_PUBLIC || r >> 3 == inst.start_region() as i64 >> 3;
                            if r >= 0 && ours && !old.regions.contains(&r) {
                                loading.push(r as i32);
                            }
                        }
                        if new.table_entry() != old.table_entry() {
                            let (region, token) = new.table_entry();
                            info!("activity host: instance {:#x}: connection {} in region {region} with token {token}",
                                  self.instance, self.connection);
                            moved = true;
                        }
                        inst.slice_sets.insert(self.connection, new);
                        if let Some((state, target)) = inst.teleport {
                            if new.regions[0] == target {
                                info!("activity host: instance {:#x}: the group is in region {target}; teleport request dropped", self.instance);
                                inst.teleport = None;
                                moved = true;
                            } else if state == 1 && new.regions[1] == target {
                                info!("activity host: instance {:#x}: the client moves to region {target}; teleport request finished (3)", self.instance);
                                inst.teleport = Some((3, target));
                                moved = true;
                            }
                        }
                    }
                }
                if !loading.is_empty() {
                    self.declare_regions(&loading, from);
                }
                let Some(data) = find_region_session(m.data) else {
                    return match all.get(&self.instance) {
                        Some(inst) if moved => vec![(HOST_MEMBERSHIP, inst.push_membership(self.connection))],
                        _ => Vec::new(),
                    };
                };
                // the public host is linked when the ambassador joins it (see join)
                if let Some(inst) = all.get_mut(&self.instance).filter(|i| i.kind != INSTANCE_PUBLIC) {
                    let region = report.session_region.unwrap_or(inst.region_of(self.connection));
                    if !inst.sessions.iter().any(|r| r.region == region) {
                        inst.sessions.push(RegionSession { data: Vec::new(), host: 0, region });
                    }
                    let r = inst.sessions.iter_mut().find(|r| r.region == region).expect("just added");
                    if r.data != data {
                        info!("activity host: instance {:#x}: region {region} session {} on public host {:#x}",
                              self.instance, crate::pb::hex(&data[..8]), r.host);
                        r.data = data;
                        moved = true;
                    }
                    if moved {
                        return vec![(HOST_MEMBERSHIP, inst.push_membership(self.connection))];
                    }
                }
                Vec::new()
            }
            CLIENT_REQUEST_PEER_RESERVATION => {
                // {u32 request, {count, up to 20 {.., identity 0x80800C2D}}} (0x80800BB9): the
                // session host reserves slots for its fireteam members before they join; the
                // membership then lists them, which is what lets their activity clients start
                // ("waiting for session host to include us in the registered peer mask").
                let v = invest::decode(&mut BitReader::new(m.data), TYPE_PEER_RESERVATION);
                let ids: Vec<Value> = match &v {
                    Value::Struct(f) => match f.get(1).cloned().flatten() {
                        Some(Value::Struct(g)) => match g.get(1).cloned().flatten() {
                            Some(Value::Array(a)) => a
                                .into_iter()
                                .flatten()
                                // each element is (or wraps) the identity block
                                .filter_map(|e| match e {
                                    Value::Struct(x) if x.len() == 1 => x[0].clone(),
                                    v @ Value::Struct(_) => Some(v),
                                    _ => None,
                                })
                                .collect(),
                            _ => vec![],
                        },
                        _ => vec![],
                    },
                    _ => vec![],
                };
                info!("activity host: instance {:#x}: peer reservation for {} players: {}", self.instance, ids.len(),
                      invest::show(&v));
                let mut all = instances().lock().unwrap();
                if let Some(inst) = all.get_mut(&self.instance) {
                    for id in ids {
                        let machine = machine_of(&id);
                        if !inst.members.iter().any(|(_, q, _)| machine_of(&q.identity) == machine) {
                            inst.members.push((0, Player { identity: id, properties: None }, None));
                        }
                    }
                    let mm = inst.membership();
                    for (c, _, push) in &inst.members {
                        if *c != self.connection {
                            if let Some(push) = push {
                                let _ = push.send((HOST_MEMBERSHIP, mm.clone()));
                            }
                        }
                    }
                    return vec![(HOST_MEMBERSHIP, mm)];
                }
                Vec::new()
            }
            CLIENT_INCIDENT => {
                // whose the player's own doings are: its mission host's, where there is one
                let mine = !self.tell_mission(m.data);
                let envelope = parse_envelope(m.data).unwrap_or_default();
                let incidents = envelope.incidents.clone();
                let names: Vec<String> = incidents.iter().map(|&t| format!("{t} {}", incident_name(t))).collect();
                if self.logged_bodies.insert((incidents.first().copied().unwrap_or(0), format!("{incidents:?}"))) {
                    info!("activity host: client incidents [{}]; {}-byte body {}", names.join(", "), envelope.body.len(), crate::pb::hex(&envelope.body));
                }
                let back = [INCIDENT_PLAYER_SPAWNED, INCIDENT_PLAYER_SPAWNED_INITIAL, INCIDENT_PLAYER_RESURRECTED].iter().any(|i| incidents.contains(i));
                let died = incidents.contains(&INCIDENT_PLAYER_DIED);
                if mine && (died || back) {
                    if let Some(i) = instances().lock().unwrap().get_mut(&self.instance) {
                        if died { i.wipe.died(self.connection) } else { i.wipe.came_back(self.connection) }
                    }
                }
                if mine && died {
                    crate::quests::fought(None);
                    self.score.deaths += 1;
                }
                if mine && incidents.contains(&crate::loot::INCIDENT_TUTORIAL_CHEST) && !std::mem::replace(&mut self.chest_opened, true) {
                    match crate::loot::open_tutorial_chest() {
                        Ok(item) => info!("activity host: the chest gives item {item}"),
                        Err(e) => warn!("activity host: the chest gives nothing: {e}"),
                    }
                }
                // A kill the player made: one envelope whose chain names `kill` (1825) after
                // `any_kill` (734), with qualifiers; a death is `player_died`, 2079. A public area's combatants
                // kill one another too, and that is reported alike: the body says who did it.
                if mine && incidents.contains(&INCIDENT_KILL) && !incidents.contains(&INCIDENT_PLAYER_DIED) {
                    let names: Vec<&str> = incidents.iter().map(|&t| incident_name(t)).collect();
                    let report = kill_report(&envelope.body);
                    let by = if report.as_ref().is_some_and(|k| k.by_combatant) { "a combatant" } else { "the player" };
                    info!("activity host: {by} killed something ({}): {report:x?}", names.join(", "));
                    if let Some(kill) = report.filter(|k| !k.by_combatant && !k.of_player) {
                        crate::quests::fought(Some(kill));
                    }
                    if by == "the player" {
                        self.score.kills += 1;
                        if let Some(w) = &self.script {
                            w.lock().unwrap().killed();
                        }
                        crate::rewards::activity_event(crate::rewards::ActivityEvent::Kill { combatant: 0 });
                    }
                }
                // The object's sense says the same (`script_senses`), but not every usable object is sensed.
                if incidents.contains(&INCIDENT_INTERACTION) {
                    let id = interaction_identifier(&envelope.body);
                    let mut rows: Vec<_> = id.map_or(&[][..], crate::sensor::identified).iter().filter(|k| self.script_groups.contains(&k.group)).copied().collect();
                    if rows.is_empty() {
                        // One without a name, which the client does not sense either: it can only be told apart when
                        // the scripts have one such object open.
                        let open = self.objects.iter().filter(|(k, o)| o.present && o.enabled == Some(true) && !crate::sensor::use_is_reported(**k));
                        rows.extend(open.map(|(k, _)| *k));
                        rows.truncate(if rows.len() == 1 { 1 } else { 0 });
                    }
                    info!("activity host: the player used {:08X} ({rows:?})", id.unwrap_or(0));
                    if let Some(w) = &self.script {
                        let class = self.character.and_then(|c| crate::account::read(|a| a.characters.iter().find(|x| x.id as u64 == c).map(|x| crate::invest::creation_class(&x.creation))));
                        let mut w = w.lock().unwrap();
                        w.used.extend(rows);
                        w.user_class = class.map(|c| c as i64);
                    }
                }
                if incidents.iter().any(|t| PICKUPS.contains(t)) {
                    if let Some(w) = &self.script {
                        let of = w.lock().unwrap().picked_up(|id| body_has(&envelope.body, id));
                        info!("activity host: something was picked up ({incidents:?}): of {of:?}");
                    }
                }
                let ended: Vec<_> = self.rows.as_ref().map_or(Vec::new(), |tb| scan_refs(m.data, &tb.groups())).into_iter().filter(|k| k.kind == crate::sensor::kind::CINEMATIC).collect();
                for &t in &incidents {
                    if let (Some(w), Some(h)) = (&self.script, incident_hash(t)) {
                        *w.lock().unwrap().incidents.entry(h).or_default() += 1;
                    }
                    if t == INCIDENT_PLAYER_SPAWNED_INITIAL || t == INCIDENT_PLAYER_SPAWNED {
                        // the scripts' all_players_are_ready: the player is in the world with a body
                        if let Some(w) = &self.script {
                            w.lock().unwrap().ready = true;
                        }
                    }
                    // A cinematic is over when the client says it finished (891). One the player skips (1726) is stopped by
                    // the host, and the client reports it finished once it has faded and put its camera back: until then
                    // nothing may move on. A player taken to the mission's own slice set before that stayed behind a
                    // black screen for good (B0357).
                    let of_another = !ended.is_empty() && !ended.iter().any(|k| Some(*k) == self.playing || Some(*k) == self.script_cinematic);
                    if of_another || !(t == INCIDENT_CINEMATIC_FINISHED || t == INCIDENT_CINEMATIC_SKIP) {
                        continue;
                    }
                    let Some(k) = self.script_cinematic.or(self.playing) else { continue };
                    info!("activity host: cinematic {:08X}/{}/{}: {}", k.group, k.kind, k.index, incident_name(t));
                    if let Some(tb) = self.rows.as_mut() {
                        tb.play_cinematic(k, false, std::time::Instant::now());
                    }
                    if t == INCIDENT_CINEMATIC_SKIP {
                        continue;
                    }
                    if let (Some(k), Some(w)) = (self.script_cinematic.take(), &self.script) {
                        w.lock().unwrap().cinematics_done.insert(k);
                        self.back_from_cinematic();
                    } else {
                        self.next_cinematic();
                    }
                }
                // Row references anywhere in the incidents, found by the groups the rows are
                // named by (as a sensor client ref: u32 group, 6-bit kind + 1, 16-bit index + 0x8000).
                if let Some(tb) = self.rows.as_mut() {
                    let refs: Vec<_> = scan_refs(m.data, &tb.groups()).into_iter().filter(|k| tb.knows(k)).collect();
                    for k in refs {
                        if k.kind != crate::sensor::kind::PLAYER_TRIGGER {
                            if self.named_rows.insert(k) {
                                info!("activity host: client incident names row {:08X}/{}/{}", k.group, k.kind, k.index);
                            }
                            continue;
                        }
                        tb.bound(&k);
                        if !self.named_rows.insert(k) {
                            continue;
                        }
                        // A trigger at arming 0 reports every second while the player is in its
                        // volume. The live host answered the first report by re-sending the trigger
                        // with a new arming (D1 Reimagined's capture: 0x0707); a trigger fires at most
                        // once per arming, so that ends the reports.
                        self.arming = self.arming.wrapping_add(0x0101).max(1);
                        let armed = Value::Struct(vec![Some(Value::Bool(true)), Some(Value::Int(self.arming as i64))]);
                        let sent = tb.set_value(k, armed);
                        info!("activity host: player trigger {:08X}/{}/{} fired; re-armed at {:#06x} ({})",
                              k.group, k.kind, k.index, self.arming, if sent { "sent" } else { "not a served row" });
                        if let Some(w) = &self.script {
                            w.lock().unwrap().triggered.insert(k);
                        }
                    }
                }
                if incidents.is_empty() {
                    warn!("activity host: client incidents not decoded: {}", crate::pb::hex(&m.data[..m.data.len().min(64)]));
                }
                Vec::new()
            }
            t => {
                // Periodic messages (e.g. 15) are logged once.
                if self.logged.insert(t) || m.data.len() > 1 {
                    warn!("activity host: client message type {t} ({} bytes, unhandled): {}", m.data.len(),
                          crate::pb::hex(&m.data[..m.data.len().min(256)]));
                }
                Vec::new()
            }
        }
    }
}

impl Host {
    fn instance(&self) -> Vec<u8> {
        let (index, mut insertion) = self.activity.unwrap_or((-1, -1));
        // D1B_INSERTION=<n> (research): answer with this insertion point instead of the
        // requested one (the client asks for -1, "default", which the real host resolves)
        if let Some(n) = std::env::var("D1B_INSERTION").ok().and_then(|v| v.parse().ok()) {
            info!("activity host: insertion point {insertion} -> {n} (D1B_INSERTION)");
            insertion = n;
        }
        match scenario_for(index) {
            Some(sc) => {
                let checksum = if self.kind == INSTANCE_PUBLIC { sc.checksum_public } else { sc.checksum };
                let start = instances().lock().unwrap().get(&self.instance).map_or(start_region(self.kind, index), |i| i.start_region());
                instance(&sc.name, checksum, sc.bubbles, &sc.absent_bubbles, index, insertion, start)
            }
            None => {
                warn!("activity host: no scenario known for activity index {index}");
                instance("", 0, 0, &[], index, insertion, 0)
            }
        }
    }
}

/// The entity index grant for the member in `slot` of its instance.
pub fn entity_indices(slot: usize) -> Vec<u8> {
    // D1B_GRANT_ALL_INDICES (research): grant the host's range too
    let grant_all = std::env::var_os("D1B_GRANT_ALL_INDICES").is_some();
    let per = CLIENT_INDEX_WORDS.len() / CLIENT_INDEX_SLICES;
    let start = CLIENT_INDEX_WORDS.start + (slot % CLIENT_INDEX_SLICES) * per;
    let mine = start..start + per;
    let words = (0..ENTITY_INDEX_WORDS)
        .map(|i| Some(Value::Int(if mine.contains(&i) || grant_all { 0xFFFF_FFFF } else { 0 })))
        .collect();
    let mut w = BitWriter::default();
    invest::encode(&mut w, TYPE_ENTITY_INDICES, &Value::Struct(vec![Some(Value::Array(words))]));
    w.finish()
}

/// The identity block at the start of a join request.
pub fn join_identity(data: &[u8]) -> Value {
    invest::decode(&mut BitReader::new(data), TYPE_IDENTITY)
}

/// Join result accepting the request: identity echoed (nonce must match), result 0.
pub fn join_result(identity: &Value) -> Vec<u8> {
    let v = Value::Struct(vec![Some(identity.clone()), Some(Value::Int(0))]);
    let mut w = BitWriter::default();
    invest::encode(&mut w, TYPE_JOIN_RESULT, &v);
    w.finish()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn join_roundtrip() {
        let id = Value::Struct(vec![Some(Value::Int(649274874)), Some(Value::Int(0x4D31_4148_0000_0001))]);
        let bytes = join_result(&id);
        let back = invest::decode(&mut BitReader::new(&bytes), TYPE_JOIN_RESULT);
        let Value::Struct(f) = back else { panic!() };
        let Some(Value::Struct(ident)) = &f[0] else { panic!() };
        assert_eq!(ident[0], Some(Value::Int(649274874)));
        assert_eq!(ident[1], Some(Value::Int(0x4D31_4148_0000_0001)));
        assert_eq!(f[1], Some(Value::Int(0)));
        assert_eq!(&bytes[..4], &649274874u32.to_be_bytes());
    }

    #[test]
    fn incident_names_from_the_registry() {
        assert_eq!(incident_name(3403), "player_trigger");
        assert_eq!(incident_name(566), "player_spawned");
        assert_eq!(incident_name(734), "any_kill");
        assert_eq!(incident_name(0), "unnamed");
    }

    /// A recorded body: a Fallen Dreg killed the player, a female human Hunter.
    #[test]
    fn a_kill_says_who_and_how() {
        let body = crate::pb::unhex("0347e1a54400000000e1cf9e77fbfa1f442ce6223de3220cb2c46e00b600000000882a2b8500000006e0000000001880000000043018800400000000383000012a99f5738515c08e4ee2e047277160000000000000001000000000000000080000000000000000c08e4ee2b83302393b8b811c9dc59000000003873e79d34c5052000000006073ed70ef57b428a07c99a2189b298ebe4ebf50786b5256053798ac3244ebf50786b52560526501206bf06ca39abcf6a2d9800000000000000000");
        let k = kill_report(&body).unwrap();
        let tag = tag_hash;
        assert!(k.by_combatant && k.killer == tag("fallen_dreg"));
        assert_eq!(k.victim_tags, ["hunter", "female", "human"].map(tag));
        assert!(k.how.contains(&tag("dreg")) && k.how.contains(&tag("direct")) && k.killer_tags.contains(&tag("dreg")));
        assert_eq!(kill_report(&body[..100]), None);
        assert!(k.of_player && k.element == 2);
        // in a public area: one combatant killed another
        let k = kill_report(&crate::pb::unhex("7772eede4400000000e1cf9e77fbfa1ccbf86e1cecdfc207eaae16004282200001fa44b08b00000028e00000000041800000000120418008000000001880000139ffee4e251db268e214d934710a60000000000000001000000000000000080000000000000004aa67d5ce145702393b8b811c9dc58000000000000000400000000000000020000000000000001811c9dc5c08e4ee28201dbb23a3ebad532d491355b6bc9830184c4fe8c15491355b6bc9830193afd41e1ad49581480000000000000000"));
        let k = k.unwrap();
        assert!(k.by_combatant && !k.of_player && k.victim == tag("fallen_dreg") && k.victim_tags.contains(&tag("dreg")));
        // the player's burning grenade killed a Dreg
        let k = kill_report(&crate::pb::unhex("4cd427014400000000e1cf9e77fd2a1f8e0e8e2227c27a0cafb58600427f000000882a2b85000000072000000000383000002006803830300000000018800000302393b8ae0cc08e4ee2e04727716400000000e1cf9e74d31414800000001894d554e5ad8acf4caa67d5ce145702393b8b75fa83c38000000000000000400000000000000020000000000000000082000008cb3dc27f44e2f15ec501206bf06ca39abcf6a2d98a82facc46501206bf06ca39abcf6a2d984ebf50786b525605200000000000000000")).unwrap();
        assert_eq!((k.by_combatant, k.of_player, k.element, k.victim), (false, false, 3, tag("fallen_dreg")));
        assert!(k.how.contains(&tag("burn")) && k.victim_tags.contains(&tag("dreg")));
    }

    #[test]
    fn an_interaction_names_the_object_used() {
        // 0x80802F35: who (99 bits) and where (204) come first, so the identifier is at bit 303
        let mut w = BitWriter::default();
        for _ in 0..303 {
            w.bit(false);
        }
        w.bits(0x67FB_6149, 32);
        w.bits(0, 64);
        w.bits(0, 64);
        assert_eq!(interaction_identifier(&w.finish()), Some(0x67FB_6149));
        assert_eq!(interaction_identifier(&[0; 60]), None);
        assert_eq!(interaction_identifier(&[0xFF; 4]), None, "cut short");
    }

    /// A host with these rows and a mission's scripts beside it.
    /// The outro of A Guardian Rises is in 105, a set of the hangar's bubble that only has cinematics; its other
    /// cinematics are in the sets their phases are played in.
    #[test]
    fn a_cinematic_is_looked_for_in_the_sets_that_declare_it() {
        let t = crate::sensor::world_tables().unwrap();
        let film = |index, from| {
            let k = crate::sensor::RowKey { group: 0x992B_B471, kind: crate::sensor::kind::CINEMATIC, index };
            let (world, _, group) = t.activity(164).unwrap();
            t.slice_set_with(world, group, k, from)
        };
        assert_eq!(film(29, 104), Some(105));
        assert_eq!(film(1, 112), Some(113));
        assert_eq!(film(10, 24), Some(24));
        assert_eq!(film(999, 24), None);
    }

    /// Where neither a capture nor the packages say where a mission starts, its script does.
    #[test]
    fn a_missions_script_says_where_it_starts() {
        let said: Vec<(i32, Option<i32>)> = [612, 556, 251, 164].map(|i| (i, scenario_for(i).unwrap().script_start())).to_vec();
        // Ritual of Sacrifice, The Shadow Thief; two whose start is known too: a capture has 0 and 112
        assert_eq!(said, [(612, Some(88)), (556, Some(24)), (251, Some(0)), (164, Some(112))]);
        let unknown = |i: i32| scenario_for(i).is_some_and(|s| s.capture_start.or(s.start_region).is_none());
        assert!(unknown(612) && unknown(556) && !unknown(251) && !unknown(164));
    }

    fn scripted(rows: &[crate::sensor::RowKey]) -> (Host, crate::script::Shared) {
        let declared: Vec<_> = rows.iter().map(|&key| crate::sensor::Declared { key, has_a: true, has_b: true }).collect();
        let shared: crate::script::Shared = Default::default();
        let mut h = Host::default();
        h.script = Some(shared.clone());
        h.rows = Some(crate::sensor::RowTable::new(0, &declared, rows[0].group));
        (h, shared)
    }

    #[test]
    fn a_missions_scripts_hear_what_happens_in_a_public_area() {
        // The client tells the area's host alone that the player is in the world.
        let me = Value::Struct(vec![Some(Value::Int(77))]);
        let host = |kind, connection| Instance {
            activity: (78, -1), kind, members: vec![(connection, Player { identity: me.clone(), properties: None }, None)], sessions: Vec::new(),
            public_region: None, slice_sets: Default::default(), teleport: None, way: Vec::new(), wipe: Default::default(), inbox: Default::default(),
        };
        let (mission, area) = (0x7e57_0001, 0x7e57_0002);
        instances().lock().unwrap().extend([(mission, host(INSTANCE_PRIVATE, 7001)), (area, host(INSTANCE_PUBLIC, 7002))]);
        let ear = |instance, connection, kind| {
            let (mut h, w) = scripted(&[crate::sensor::RowKey { group: 0x10, kind: crate::sensor::kind::OBJECT, index: 1 }]);
            (h.instance, h.connection, h.kind, h.activity, h.machine) = (instance, connection, kind, Some((78, -1)), machine_of(&me));
            (h, w)
        };
        let ((mut m, heard), (mut a, _)) = (ear(mission, 7001, INSTANCE_PRIVATE), ear(area, 7002, INSTANCE_PUBLIC));
        let spawned = encode_envelope(&Incidents { incidents: vec![INCIDENT_PLAYER_SPAWNED, INCIDENT_PLAYER_SPAWNED_INITIAL], body: vec![0; 76] });
        a.on_client(&ClientMessage { target: area, ty: CLIENT_INCIDENT, data: &spawned });
        assert!(!heard.lock().unwrap().ready);
        m.read_inbox();
        assert!(heard.lock().unwrap().ready);
        // and once only
        assert!(instances().lock().unwrap()[&mission].inbox.is_empty());
        let mut all = instances().lock().unwrap();
        (all.remove(&mission), all.remove(&area));
    }

    #[test]
    fn a_deleted_object_goes_out_as_a_new_incarnation_that_is_not_there() {
        use crate::script::{Command, ObjectOp};
        let k = crate::sensor::RowKey { group: 0x10, kind: crate::sensor::kind::OBJECT, index: 1 };
        let (mut h, w) = scripted(&[k]);
        w.lock().unwrap().commands.extend([Command::Object(k, ObjectOp::Create), Command::Object(k, ObjectOp::Enable)]);
        h.script_tick();
        assert_eq!((h.objects[&k].incarnation, h.objects[&k].present, h.objects[&k].enabled), (1, true, Some(true)));
        w.lock().unwrap().commands.push(Command::Object(k, ObjectOp::Destroy));
        h.script_tick();
        assert_eq!((h.objects[&k].incarnation, h.objects[&k].present), (2, false));
    }

    #[test]
    fn the_scripts_hear_what_the_client_senses() {
        use crate::script::Command;
        use crate::sensor::{kind, tests::*, RowKey};
        let int = |v: i64| Some(Value::Int(v));
        let row = |kind, index| RowKey { group: 0xFC0E_45A3, kind, index };
        let (object, monitor, squad, member) = (row(kind::OBJECT, 1), row(kind::PLAYER_MONITOR, 2), row(kind::SQUAD, 24), row(kind::ACTOR, 25));
        let (mut h, w) = scripted(&[object, monitor, squad]);
        w.lock().unwrap().commands.push(Command::Place(squad));
        let squad_sense = |generation, dead| {
            let mut f: Vec<Option<Value>> = vec![None; 11];
            f[0] = int(generation);
            f[6] = int(0);
            f[7] = Some(Value::Bool(false));
            f[8] = Some(Value::Bool(false));
            f[10] = Some(Value::Struct(vec![int(1), Some(Value::Array(vec![int(dead)]))]));
            Value::Struct(f)
        };
        // a sense that came before the host took the placement up says nothing
        h.script_senses(&sense_of(&[(squad, squad_sense(1, 0))]));
        assert_eq!(w.lock().unwrap().members_alive.get(&member), None);
        h.script_tick();
        let inside = Value::Struct(vec![Some(Value::Bool(true)), Some(Value::Bool(true)), int(1), int(0)]);
        let used = object_sense(&[(crate::sensor::INTERACTABLE_SENSE_TYPE, vec![Some(Value::Bool(true)), int(0)])]);
        h.script_senses(&sense_of(&[(squad, squad_sense(1, 0)), (monitor, inside), (object, used)]));
        {
            let w = w.lock().unwrap();
            assert_eq!(w.members_alive.get(&member), Some(&true));
            assert_eq!(w.monitors.get(&monitor), Some(&(true, 1)));
            assert!(w.used.contains(&object));
        }
        h.script_senses(&sense_of(&[(squad, squad_sense(1, 1))]));
        assert_eq!(w.lock().unwrap().members_alive.get(&member), Some(&false));
    }

    #[test]
    fn a_carrier_has_its_squad_until_the_client_says_it_let_go() {
        use crate::members::{tests::sense, Order, CARRIED, LET_GO, PLACED};
        use crate::script::{Command, MemberOp};
        use crate::sensor::{kind, tests::*, RowKey};
        use crate::squads::NoBodies;
        let row = |kind, index| RowKey { group: 0x2495_F541, kind, index };
        // The Dark Beyond's west dropship, its pilot's row, and a squad it brings
        let (ship, pilot, drop) = (row(kind::SQUAD, 33), row(kind::ACTOR, 34), row(kind::SQUAD, 22));
        let (mut h, w) = scripted(&[ship, pilot, drop]);
        let tell = |h: &mut Host, c: &[Command]| {
            w.lock().unwrap().commands.extend_from_slice(c);
            h.script_tick();
        };
        w.lock().unwrap().own.insert(pilot);
        tell(&mut h, &[Command::Member(pilot, MemberOp::Place), Command::Member(pilot, MemberOp::Execute(vec![Order::Sleep(1.0)]))]);
        let s = &h.squads[&ship];
        assert_eq!((s.generation, s.own, s.none, s.wanted(1)), (1, 1, Some(NoBodies::NotPlaced), vec![0]), "no second body in the pilot's cell");
        assert!(h.rows.as_ref().unwrap().has_value(&pilot));
        assert_eq!(h.squad_alive(ship), None, "not sensed yet");
        h.script_senses(&sense_of(&[(pilot, sense(1, (1, 0), (0, false), 15, false))]));
        {
            let w = w.lock().unwrap();
            assert_eq!((w.squad_alive[&ship], w.members_alive[&pilot], w.member_health[&pilot], w.member_busy[&pilot]), (1, true, 1.0, true));
        }
        w.lock().unwrap().dropping.insert(pilot);
        tell(&mut h, &[Command::Place(drop), Command::Member(pilot, MemberOp::Drop(drop))]);
        assert_eq!((h.squads[&drop].mode, h.squads[&drop].generation, h.members[&pilot].drop_id), (CARRIED, 1, 1));
        // the client is at it; then it is done
        h.script_senses(&sense_of(&[(pilot, sense(1, (1, 1), (1, true), 15, false))]));
        let told = || {
            let w = w.lock().unwrap();
            (w.dropping.len(), w.member_busy[&pilot], w.member_health[&pilot])
        };
        assert_eq!((h.squads[&drop].mode, told()), (CARRIED, (1, false, 1.0)));
        h.script_senses(&sense_of(&[(pilot, sense(1, (1, 1), (1, false), 15, false))]));
        assert_eq!((h.squads[&drop].mode, told().0, h.drops.len()), (LET_GO, 0, 0));
        // shot down with another one: whoever is still missing comes without it
        tell(&mut h, &[Command::Respawn(drop), Command::Member(pilot, MemberOp::Drop(drop))]);
        assert_eq!((h.squads[&drop].mode, h.squads[&drop].generation, h.members[&pilot].drop_id), (CARRIED, 2, 2));
        h.script_senses(&sense_of(&[(pilot, sense(1, (1, 1), (2, true), 0, true))]));
        assert_eq!((h.squads[&drop].mode, h.squad_alive(ship), told().2), (LET_GO, Some(0), 0.0));
        // and a carrier that is gone is given nobody
        tell(&mut h, &[Command::Respawn(drop), Command::Member(pilot, MemberOp::Drop(drop))]);
        assert_eq!((h.squads[&drop].mode, h.members[&pilot].drop_id), (PLACED, 2));
        // put away: its bodies are deleted, and it can be placed anew
        tell(&mut h, &[Command::SquadAway(drop, false)]);
        assert_eq!((h.squads[&drop].generation, h.squads[&drop].none), (4, Some(NoBodies::Removed)));
        tell(&mut h, &[Command::Place(drop)]);
        assert_eq!((h.squads[&drop].generation, h.squads[&drop].none), (5, None));
    }

    #[test]
    fn a_drop_the_client_never_finishes_has_an_end() {
        use crate::members::{CARRIED, LET_GO};
        use crate::script::{Command, MemberOp};
        use crate::sensor::{kind, RowKey};
        let row = |kind, index| RowKey { group: 0x2495_F541, kind, index };
        let (pilot, drop) = (row(kind::ACTOR, 34), row(kind::SQUAD, 22));
        let (mut h, w) = scripted(&[pilot, drop]);
        w.lock().unwrap().dropping.insert(pilot);
        w.lock().unwrap().commands.extend([Command::Member(pilot, MemberOp::Place), Command::Place(drop), Command::Member(pilot, MemberOp::Drop(drop))]);
        h.sensor_tick();
        assert_eq!(h.squads[&drop].mode, CARRIED);
        let Some(long_ago) = std::time::Instant::now().checked_sub(DROP_LIMIT + std::time::Duration::from_secs(1)) else { return };
        h.drops.insert(pilot, long_ago);
        h.sensor_tick();
        assert_eq!((h.squads[&drop].mode, w.lock().unwrap().dropping.len()), (LET_GO, 0));
    }

    #[test]
    fn an_activity_ends_after_its_results() {
        use crate::script::Command;
        let life = crate::sensor::RowKey { group: 0x10, kind: crate::sensor::kind::LIFETIME, index: 0 };
        let (mut h, w) = scripted(&[life]);
        w.lock().unwrap().commands.extend([Command::Complete, Command::EndGame(0.2)]);
        h.sensor_tick();
        assert!(h.completed && h.ends_at.is_some());
        std::thread::sleep(std::time::Duration::from_millis(250));
        h.sensor_tick();
        assert!(h.ends_at.is_none());
    }

    #[test]
    fn finds_a_row_ref_at_any_bit() {
        // 13 bits of something, then {0x992BB471, kind 29 + 1 (7 bits), index 30 + 0x8000}, then more
        let mut bits = String::from("1011001110101");
        bits += &format!("{:032b}{:07b}{:016b}", 0x992B_B471u32, 30, 0x8000 + 30);
        bits += "0110";
        let mut data = vec![0u8; bits.len().div_ceil(8)];
        for (i, c) in bits.chars().enumerate() {
            if c == '1' {
                data[i >> 3] |= 0x80 >> (i & 7);
            }
        }
        let groups = [0x992B_B471u32].into_iter().collect();
        let refs = scan_refs(&data, &groups);
        assert_eq!(refs, vec![crate::sensor::RowKey { group: 0x992B_B471, kind: 29, index: 30 }]);
        // another group is not a ref
        assert!(scan_refs(&data, &[0x1234_5678u32].into_iter().collect()).is_empty());
    }
}

#[cfg(test)]
mod instance_tests {
    use super::*;

    #[test]
    fn activity_table_from_the_packages() {
        assert_eq!(activity_table().len(), 653);
        let tower = scenario_for(1).expect("tower");
        assert_eq!((tower.name.as_str(), tower.checksum, tower.checksum_public, tower.bubbles),
                   ("city_tower_default1", 0x2434_0499, 0xD067_231D, 5));
        // the prologue: the checksum and bubble count the client checked in a played run
        let prologue = scenario_for(164).expect("prologue");
        assert_eq!((prologue.name.as_str(), prologue.checksum, prologue.bubbles), ("act_cosmo_m0_highway", 0x8FE0_7299, 22));
        assert_eq!(activity_hash(164), Some(0x6E0D_AE89));
        // the intro phase's slice set, where the live host started it and the revive plays
        assert_eq!((prologue.start_region, prologue.capture_start), (Some(113), Some(113)));
        assert_eq!(start_region(INSTANCE_PRIVATE, 164), 113);
        assert_ne!(INSTANCE_PRIVATE, INSTANCE_PUBLIC);
        assert_eq!(start_region(INSTANCE_PUBLIC, 164), 0);
        // the Tower: no phases; the live host started it in the plaza
        assert_eq!((tower.start_region, tower.capture_start, tower.mission_start()), (None, Some(24), 24));
        // the Cosmodrome patrol starts in a public region, the Steppes
        let patrol = scenario_for(93).expect("patrol");
        assert_eq!(patrol.public_regions, vec![0, 48, 56, 88, 96, 160]);
        assert_eq!((patrol.start_region, patrol.capture_start, patrol.mission_start()), (None, Some(56), 56));
        // a phase set that is not public and has no cinematic falls back to its bubble's base set; a public one is kept
        let mut sc = Scenario { start_region: Some(49), capture_start: None, ..patrol.clone() };
        assert_eq!(sc.mission_start(), 48);
        sc.public_regions.push(49);
        assert_eq!(sc.mission_start(), 49);
        sc.capture_start = Some(64);
        assert_eq!(sc.mission_start(), 64);
        // gen-0 Earth patrol: its scenario name has no plain tag in the packages
        assert!(scenario_for(8).is_none() && activity_hash(8) == Some(0xD950_510D));
        assert!(scenario_for(653).is_none() && activity_hash(653).is_none());
    }

    #[test]
    fn instance_name_roundtrip() {
        let bytes = instance("act_cosmo_m0_highway", 0x8FE0_7299, 22, &[], 164, -1, 112);
        let v = invest::decode(&mut BitReader::new(&bytes), TYPE_INSTANCE);
        let s = invest::show(&v);
        // @0x54 the start region, @0x58 the spawn hash (FNV-1 of "": the default), then the checksum
        assert!(s.contains("], 112, -2128831035, -1881116007, {"), "{s}");
        assert!(s.contains("\"act_cosmo_m0_highway\""), "{s}");
    }

    /// Crota's End uses three of its world's fifteen bubbles: the others must be named as none, or the load fails.
    #[test]
    fn a_bubble_without_slice_sets_is_none() {
        let sc = scenario_for(15).unwrap();
        assert_eq!((sc.name.as_str(), sc.bubbles, sc.absent_bubbles.len()), ("moon_raid_1", 15, 12));
        let bytes = instance(&sc.name, sc.checksum, sc.bubbles, &sc.absent_bubbles, 15, 0, 16);
        let Value::Struct(v) = invest::decode(&mut BitReader::new(&bytes), TYPE_INSTANCE) else { panic!() };
        let Some(Value::Struct(state)) = &v[0] else { panic!() };
        let Some(Value::Array(sets)) = &state[5] else { panic!("{:?}", state[5]) };
        let sets: Vec<i64> = sets.iter().take(15).map(|s| s.as_ref().unwrap().int()).collect();
        assert_eq!(sets, [0, -1, 0, -1, 0, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1]);
    }

    #[test]
    fn the_teleport_request_is_in_the_region_table() {
        let m = membership_with(&[], &[], &[], &[], Some((1, 112)), (3, 4));
        let mut r = BitReader::new(&m);
        assert!(r.bit());
        let Value::Struct(f) = invest::decode(&mut r, TYPE_MEMBERSHIP) else { panic!() };
        let Some(Value::Struct(table)) = &f[3] else { panic!() };
        let Some(Value::Struct(req)) = &table[2] else { panic!("no request") };
        assert_eq!(req[0].as_ref().map(Value::int), Some(1));
        let Some(Value::Struct(to)) = &req[1] else { panic!() };
        assert_eq!(to[1].as_ref().map(Value::int), Some(112));
        // the wipe's number and state stand before it
        let Some(Value::Struct(wipe)) = &table[1] else { panic!("no wipe") };
        assert_eq!((wipe[0].as_ref().map(Value::int), wipe[1].as_ref().map(Value::int)), (Some(3), Some(4)));
        let none = membership_with(&[], &[], &[], &[], None, (0, 0));
        let mut r = BitReader::new(&none);
        r.bit();
        let Value::Struct(f) = invest::decode(&mut r, TYPE_MEMBERSHIP) else { panic!() };
        let Some(Value::Struct(table)) = &f[3] else { panic!() };
        // the field has no presence bit: without a request it goes out as the type's default,
        // state 0 (as before this field was written)
        let Some(Value::Struct(req)) = &table[2] else { panic!() };
        assert_eq!(req[0].as_ref().map(Value::int), Some(0));
    }

    #[test]
    fn slice_set_report_and_region_table() {
        // the captured update below: the target slot (region 0, with the ambassador's region
        // report), no token
        let p = crate::pb::unhex("a802000000010000000128049d1079a265f15910061400041e041801fe01fe000001fe01fe00001400041e041805a23f89fd8e0400000000005881226e3b7eac11bd58eccabcc14e24000000000000000000000000000000");
        assert_eq!(slice_set_report(&p), SliceSetReport { regions: [None, Some(0)], token: None, session_region: Some(0), wipe: None });
        // captured in patrol_deltas_com01: the initial transition (target region 0, token 1),
        // its completion (current 0, target -1), then a z-leg to the private set PRV64.64 with
        // token 2: only the target and the token are sent
        let initial = slice_set_report(&crate::pb::unhex("a80302393b8b0000000128040000000000000000010158"));
        assert_eq!(initial, SliceSetReport { regions: [None, Some(0)], token: Some(1), session_region: None, wipe: None });
        let done = slice_set_report(&crate::pb::unhex("b0060472771600000002500d398160814dc5f12e282800083c083003fc03fc000003fc03fc00002800083c08300b448883eccc080000000002d6ee51a08c85803454874ca20e0853c000000000000000000000000000000000000134c505200000000a00408e4ee2bfffffffaa008000000000000000001200"));
        assert_eq!((done.regions, done.session_region), ([Some(0), Some(-1)], Some(0)));
        let z_leg = slice_set_report(&crate::pb::unhex("a882a149b53500000080a40980"));
        assert_eq!(z_leg, SliceSetReport { regions: [None, Some(64)], token: Some(2), session_region: None, wipe: None });
        let s = SliceSets::start(0);
        assert_eq!(s.apply(&initial).table_entry(), (0, 1));
        let s = s.apply(&initial).apply(&done);
        assert_eq!(s.table_entry(), (0, 1));
        assert_eq!(s.apply(&z_leg).table_entry(), (64, 2));
        // the table: one slot moved on, one not reported yet (start region, token 1)
        assert_eq!(region_entries(&[Some((64, 2)), None], 0), vec![(0, vec![0, 1]), (64, vec![2, 0])]);
        assert_eq!(region_entries(&[Some((64, 2))], 112), vec![(64, vec![2])]);
        assert_eq!(region_entries(&[None], 112), vec![(112, vec![1])]);
        // the public region's session goes with its own entry only, not the private one's
        let sessions = [RegionSession { data: vec![7; 78], host: 5, region: 0 }, RegionSession { data: vec![9; 78], host: 6, region: 48 }];
        let table = invest::show(&region_table(&[(0, vec![0]), (64, vec![2]), (48, vec![3])], 1, &sessions, &[0, 48], None, (0, 0)));
        assert_eq!((table.matches("78, [7, 7").count(), table.matches("78, [9, 9").count()), (1, 1), "{table}");
        // a private region: @4 0, no session; a public one: @4 1, its own session and host
        assert!(table.contains("{64, 0, {0, 1, 0, true}, 1, {0, 0, [2], {0, []}, 0}}"), "{table}");
        assert!(table.contains("{48, 1, {0, 1, 0, true}, 1, {0, 0, [3], {78, [9, 9"), "{table}");
        assert!(table.contains("9]}, 6}}"), "{table}");
        // a public instance keeps no region records; it starts in the region it hosts
        let mut inst = Instance { activity: (93, -1), kind: INSTANCE_PUBLIC, members: Vec::new(), sessions: Vec::new(),
                                  public_region: None, slice_sets: Default::default(), teleport: None, way: Vec::new(), wipe: Default::default(), inbox: Default::default() };
        inst.slice_sets.insert(1, SliceSets::start(56));
        assert!(inst.regions().is_empty());
        assert_eq!(inst.start_region(), 0);
        inst.public_region = Some(48);
        assert_eq!(inst.start_region(), 48);
        inst.kind = INSTANCE_PRIVATE;
        inst.public_region = None;
        inst.members.push((1, Player { identity: Value::Int(0), properties: None }, None));
        assert_eq!((inst.start_region(), inst.regions()), (56, vec![(56, vec![1])]));
        assert_eq!(inst.region_of(1), 56);
        inst.slice_sets.insert(1, SliceSets { regions: [56, 48], token: 2 });
        assert_eq!(inst.region_of(1), 48);
        // a second public instance is linked to the mission host, not to the first public one
        let member = |kind| Instance { activity: (93, 0), kind, members: inst.members.clone(), sessions: Vec::new(), public_region: None,
                                       slice_sets: Default::default(), teleport: None, way: Vec::new(), wipe: Default::default(), inbox: Default::default() };
        let all: std::collections::HashMap<u64, Instance> =
            [(1, member(INSTANCE_PRIVATE)), (2, member(INSTANCE_PUBLIC)), (3, member(INSTANCE_PUBLIC))].into_iter().collect();
        let machine = machine_of(&Value::Int(0));
        assert_eq!(mission_host_of(&all, 3, 93, &machine), Some(1));
        assert_eq!(mission_host_of(&all, 2, 93, &machine), Some(1));
        assert_eq!((mission_host_of(&all, 1, 93, &machine), mission_host_of(&all, 3, 94, &machine)), (None, None));
    }

    #[test]
    fn region_session_in_authoritative_update() {
        // captured client_authoritative_data_update (type 21) after the ambassador created
        // its region session 883CD132:F8AC8803 at 10.0.2.15:3074
        let p = crate::pb::unhex("a802000000010000000128049d1079a265f15910061400041e041801fe01fe000001fe01fe00001400041e041805a23f89fd8e0400000000005881226e3b7eac11bd58eccabcc14e24000000000000000000000000000000");
        let d = find_region_session(&p).expect("session description");
        assert_eq!(d.len(), 78);
        assert_eq!(&d[..8], &[0x88, 0x3c, 0xd1, 0x32, 0xf8, 0xac, 0x88, 0x03]);
        assert_eq!(&d[8..14], &[10, 0, 2, 15, 0x02, 0x0c]);
    }
}

/// D1B_COMPLETE_AFTER=<seconds> (research, off by default): complete the activity that long after
/// its lifetime goes active, through the same path the scripts' completion will take. For testing
/// rewards before the scripts run.
fn complete_after() -> Option<std::time::Duration> {
    static AFTER: std::sync::OnceLock<Option<std::time::Duration>> = std::sync::OnceLock::new();
    *AFTER.get_or_init(|| {
        let v = std::env::var("D1B_COMPLETE_AFTER").ok()?.trim().parse::<f64>().ok()?;
        (v >= 0.0).then(|| std::time::Duration::from_secs_f64(v))
    })
}

/// Client message 18: incidents the client reports; the host's own go out under the same number.
pub const CLIENT_INCIDENT: u32 = 18;
const INCIDENT_PLAYER_TRIGGER: u32 = 3403;
// (the registry: 566 is player_spawned, 2014 player_spawned_initial)
const INCIDENT_PLAYER_SPAWNED_INITIAL: u32 = 2014;
const INCIDENT_PLAYER_SPAWNED: u32 = 566;
const INCIDENT_PLAYER_RESURRECTED: u32 = 3615;
const INCIDENT_KILL: u32 = 1825;
const INCIDENT_PLAYER_DIED: u32 = 2079;
/// `interaction`: a player used an object (`003c6c10`, `003c60c0`).
const INCIDENT_INTERACTION: u32 = 3569;
/// Something was taken up: `gather_material`, and the one `003f6970` sends for what a patrol mission's enemies drop, with the
/// identifier of its loot row.
const PICKUPS: [u32; 2] = [1851, 3642];
/// The head of every incident's body, and the body of a public event's, a bounty's and a patrol mission's.
const INCIDENT_HEAD: &str = "0x8080056f";
const EVENT_BODY: &str = "0x8080048c";
const INCIDENT_CINEMATIC_FINISHED: u32 = 891;
const INCIDENT_CINEMATIC_SKIP: u32 = 1726;

/// The client's incident registry (index -> name, where the name is known):
/// analysis/ps4-0133/incidents.tsv from tools/packages/incidents.py, or data/incidents.tsv beside
/// the executable.
/// The incidents by index: the hash of each one's name, and the name where it is known.
fn incident_names() -> &'static std::collections::HashMap<u32, (u32, String)> {
    static NAMES: std::sync::OnceLock<std::collections::HashMap<u32, (u32, String)>> = std::sync::OnceLock::new();
    NAMES.get_or_init(|| {
        let beside = std::env::current_exe().ok().and_then(|e| e.parent().map(|d| d.join("data").join("incidents.tsv")));
        let path = beside.filter(|p| p.is_file()).unwrap_or_else(|| {
            std::path::PathBuf::from(concat!(env!("CARGO_MANIFEST_DIR"), "/../analysis/ps4-0133/incidents.tsv"))
        });
        let text = std::fs::read_to_string(&path).unwrap_or_default();
        text.lines()
            .filter(|l| !l.starts_with('#') && !l.starts_with("index"))
            .filter_map(|l| {
                let f: Vec<&str> = l.split('\t').collect();
                let hash = u32::from_str_radix(f.get(1)?.trim_start_matches("0x"), 16).ok()?;
                Some((f.first()?.parse().ok()?, (hash, f.get(2).map_or("", |n| *n).to_string())))
            })
            .collect()
    })
}

fn incident_name(t: u32) -> &'static str {
    incident_names().get(&t).map(|(_, n)| n.as_str()).filter(|n| !n.is_empty()).unwrap_or("unnamed")
}

fn incident_hash(t: u32) -> Option<u32> {
    incident_names().get(&t).map(|(h, _)| *h)
}

/// Whether an incident's body has this word at any bit, in either order of its bytes.
fn body_has(body: &[u8], word: u32) -> bool {
    let bit = |at: usize| (body[at >> 3] >> (7 - (at & 7))) & 1;
    let mut read = 0u32;
    (0..body.len() * 8).any(|at| {
        read = read << 1 | bit(at) as u32;
        at >= 31 && (read == word || read == word.swap_bytes())
    })
}

/// Sensor client refs (type 0x808004B1: u32 group, the row kind plus 1 in 7 bits, the index plus
/// 0x8000 in 16 bits; MSB first) in a message, at any bit offset, found by a group from `groups`.
/// The layout of each incident's metadata is not decoded yet; the refs are found as the tiger test
/// harness finds them. D1 Reimagined reads a player trigger incident's (3403) trigger at its body
/// bit 303; a scan finds it there and in any other incident that names a row.
fn scan_refs(data: &[u8], groups: &std::collections::BTreeSet<u32>) -> Vec<crate::sensor::RowKey> {
    let bit = |at: usize| (data[at >> 3] >> (7 - (at & 7))) & 1;
    let read = |at: usize, n: usize| (0..n).fold(0u64, |v, i| v << 1 | bit(at + i) as u64);
    let total = data.len() * 8;
    let mut out = Vec::new();
    let mut at = 0;
    while at + 55 <= total {
        let group = read(at, 32) as u32;
        if groups.contains(&group) {
            let kind = read(at + 32, 7) as i64 - 1;
            let index = read(at + 39, 16) as i64 - 0x8000;
            if (0..127).contains(&kind) && (0..0x8000).contains(&index) {
                out.push(crate::sensor::RowKey { group, kind: kind as u8, index: index as u16 });
                at += 55;
                continue;
            }
        }
        at += 1;
    }
    out
}

/// The incident envelope (`0x8080097D`, both ways: client message 18 and the host's): a list of
/// up to 25 incident indices (5-bit count, 12 bits each), a raw u32 list (`0x808046B4`, empty in
/// every live message D1 Reimagined read), and one metadata body that serves every incident
/// listed (9-bit byte count, then the bytes; the body's type is the first incident's selector's).
#[derive(Debug, Clone, PartialEq, Default)]
pub struct Incidents {
    pub incidents: Vec<u32>,
    pub body: Vec<u8>,
}

pub const INCIDENT_ENVELOPE: &str = "0x8080097d";

pub fn parse_envelope(data: &[u8]) -> Option<Incidents> {
    let mut r = crate::invest::BitReader::new(data);
    let v = crate::invest::decode(&mut r, INCIDENT_ENVELOPE);
    if r.overrun {
        return None;
    }
    let Value::Struct(f) = v else { return None };
    let list = |i: usize| -> Vec<i64> {
        match f.get(i).cloned().flatten() {
            Some(Value::Struct(g)) => match g.get(1).cloned().flatten() {
                Some(Value::Array(a)) => a.into_iter().flatten().map(|x| match x {
                    Value::Struct(e) => e.first().cloned().flatten().map_or(0, |v| v.int()),
                    v => v.int(),
                }).collect(),
                _ => Vec::new(),
            },
            _ => Vec::new(),
        }
    };
    Some(Incidents { incidents: list(0).into_iter().map(|t| t as u32).collect(), body: list(2).into_iter().map(|b| b as u8).collect() })
}

/// The bodies of a kill's incident, and where the lists of tags start among their members: a player's kill or death, and one
/// combatant killed by another (which has two more names after the victim).
const KILL_BODIES: [(&str, usize); 2] = [("0x80803021", 5), ("0x80803023", 7)];

/// Who killed whom with what, as the client reports it. The tags are FNV-1 hashes of plain words (`dreg`, `hunter`, `direct`).
#[derive(Clone, Debug, PartialEq)]
pub struct KillReport {
    /// a combatant did it, not a player
    pub by_combatant: bool,
    /// a player was killed
    pub of_player: bool,
    /// the damage: 1 Void, 2 Arc, 3 Solar
    pub element: i64,
    pub killer: u32,
    pub victim: u32,
    /// of the damage: what did it and how
    pub how: Vec<u32>,
    pub killer_tags: Vec<u32>,
    pub victim_tags: Vec<u32>,
}

/// FNV-1.
pub fn tag_hash(name: &str) -> u32 {
    name.bytes().fold(crate::appearance::NO_HASH, |h, b| h.wrapping_mul(0x0100_0193) ^ b as u32)
}

fn kill_report(body: &[u8]) -> Option<KillReport> {
    KILL_BODIES.iter().find_map(|&(ty, lists)| {
        let mut r = crate::invest::BitReader::new(body);
        let v = crate::invest::decode(&mut r, ty);
        (!r.overrun).then(|| kill_of(&v, lists)).flatten()
    })
}

fn kill_of(v: &Value, lists: usize) -> Option<KillReport> {
    let at = |v: &Value, i: usize| if let Value::Struct(f) = v { f.get(i).cloned().flatten() } else { None };
    let who = |i: usize| -> Option<(bool, u32)> {
        let e = at(&at(v, i)?, 0)?;
        Some((matches!(at(&e, 0), Some(Value::Bool(true))), at(&e, 3).map_or(0, |h| h.int() as u32)))
    };
    let tags = |i: usize| -> Vec<u32> {
        let Some(Value::Array(a)) = at(v, i).and_then(|l| at(&l, 1)) else { return vec![] };
        a.iter().flatten().filter_map(|t| at(t, 0).map(|h| h.int() as u32).or(if let Value::Int(n) = t { Some(*n as u32) } else { None })).collect()
    };
    let ((by_combatant, killer), (of_combatant, victim)) = (who(1)?, who(2)?);
    let element = at(&at(v, 0)?, 2).map_or(0, |e| e.int());
    Some(KillReport { by_combatant, of_player: !of_combatant, element, killer, victim, how: tags(lists), killer_tags: tags(lists + 1), victim_tags: tags(lists + 2) })
}

/// What an `interaction` incident's body (`0x80802F35`, filled by `003c60c0`) names: at `+0x40` the identifier
/// of the used object's definition (`0010ae10`); None for the empty hash.
fn interaction_identifier(body: &[u8]) -> Option<u32> {
    let mut r = crate::invest::BitReader::new(body);
    let Value::Struct(f) = crate::invest::decode(&mut r, "0x80802f35") else { return None };
    let id = f.get(2)?.as_ref()?.int() as u32;
    (!r.overrun && id as i64 != crate::sensor::NONE_HASH && id != 0).then_some(id)
}

/// The envelope for incidents the host sends (message 18), with one body.
pub fn encode_envelope(e: &Incidents) -> Vec<u8> {
    let ints = |v: Vec<i64>| Value::Array(v.into_iter().map(|x| Some(Value::Int(x))).collect());
    let value = Value::Struct(vec![
        Some(Value::Struct(vec![Some(Value::Int(e.incidents.len() as i64)), Some(ints(e.incidents.iter().map(|&t| t as i64).collect()))])),
        Some(Value::Struct(vec![Some(Value::Int(0)), Some(Value::Array(Vec::new()))])),
        Some(Value::Struct(vec![Some(Value::Int(e.body.len() as i64)), Some(ints(e.body.iter().map(|&b| b as i64).collect()))])),
    ]);
    let mut w = crate::invest::BitWriter::default();
    crate::invest::encode(&mut w, INCIDENT_ENVELOPE, &value);
    w.finish()
}

fn parse_incidents(data: &[u8]) -> Vec<u32> {
    parse_envelope(data).map(|e| e.incidents).unwrap_or_default()
}

/// D1B_START_SLICE=<slice set> (research, off by default): a mission with
/// scripts starts the player in that slice set, and its scripts go from their first phase (which
/// waits for the player) straight to the first phase of that region. For testing one part of a
/// mission without playing to it: in A Guardian Rises 24 the Breach, 96 the graveyard, 104 the
/// hangar.
fn start_slice() -> Option<i32> {
    static AT: std::sync::OnceLock<Option<i32>> = std::sync::OnceLock::new();
    *AT.get_or_init(|| std::env::var("D1B_START_SLICE").ok()?.trim().parse().ok())
}

#[cfg(test)]
mod incident_tests {
    #[test]
    fn a_trigger_report_is_one_incident() {
        // captured: incident 3403 with a 49-bit body
        let d = crate::pb::unhex("0ea5862607353b48800000001c39f3cc800000001c39f3cc34d314148000000015ff1639b2f790e9f3bb3d5d2d4f400fc08e4ee280");
        let e = super::parse_envelope(&d).unwrap();
        assert_eq!(e.incidents, vec![3403]);
        // the length is in bytes: 49 of them, the rest of the 54-byte message
        assert_eq!(e.body.len(), 49);
        assert_eq!(e.body[..4], d[3..7].iter().zip(&d[4..8]).map(|(a, b)| (a << 3) | (b >> 5)).collect::<Vec<u8>>()[..]);
    }

    /// A line for the scripts: its incident, and a body of the head alone, 99 bits: the number, 3 bits of who says it (an
    /// activity host is 3 on the wire) and the host's id right after them (D1 Reimagined's reading of the live hosts'). A
    /// mission done is two incidents about the player, whose body begins the same way.
    #[test]
    fn a_patrols_host_says_its_incidents() {
        let mut h = super::Host::default();
        h.instance = 0xD1A0_0000_0000_0002;
        h.announce(0xb304_2d15);
        h.announce(0x1234_5678);  // (there is none)
        h.say_mission_done(0xb91e_0757);
        let said: Vec<_> = h.outbox.iter().map(|(ty, d)| (*ty, super::parse_envelope(d).unwrap())).collect();
        assert_eq!(said.iter().map(|(ty, e)| (*ty, e.incidents.clone())).collect::<Vec<_>>(), [(18, vec![2745]), (18, vec![462, 2840])]);
        let head = |n: u128| ((n << 72 | 3 << 69 | 0xD1A0_0000_0000_0002u128 << 5).to_be_bytes()[3..]).to_vec();
        assert_eq!(said[0].1.body, head(1));
        let (body, first) = (&said[1].1.body, head(2));
        assert_eq!((body.len(), &body[..12]), (50, &first[..12]));
    }

    #[test]
    fn a_pickup_is_found_at_any_bit() {
        let body = (0x92ed_11bfu64 << 27).to_be_bytes();
        assert!(super::body_has(&body, 0x92ed_11bf) && super::body_has(&body, 0xbf11_ed92));
        assert!(!super::body_has(&body, 0x92ed_11be) && !super::body_has(&[1, 2, 3], 0x0001_0203));
    }

    #[test]
    fn the_host_envelope_round_trips() {
        let e = super::Incidents { incidents: vec![1851, 965], body: vec![1, 2, 3, 0xFF] };
        let bytes = super::encode_envelope(&e);
        assert_eq!(super::parse_envelope(&bytes), Some(e));
    }
}
