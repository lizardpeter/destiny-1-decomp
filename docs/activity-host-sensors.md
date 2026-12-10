# Activity host: sensors, the channel that drives missions

How mission state reaches the client, and what `backend/src/ah.rs` has to send for enemies to spawn,
objectives to show and an activity to complete. This closes the question left open in
[findings-log.md](findings-log.md) ("the transport for host-spawned entities is not found").

**Provenance.** Nothing here has been verified in d1-native yet. The sources are:

- **GDC 2015**: Justin Truman (Bungie), *Shared World Shooter: Destiny's Networked Mission Architecture*,
  <https://youtu.be/Iryq1WA3bzw>, slides
  <https://media.gdcvault.com/gdc2015/presentations/Truman_Justin_Shared_World_Shooter.pdf>.
  Design intent, not a wire format.
- **D1 Reimagined** (`p3n1cillin/d1reimagined-source`, GPL-2.0; see [related-projects.md](related-projects.md)).
  It targets the **same executable** as this repo (SHA-256 `672f0341…0833`, build
  `56578.17.04.12.1251.evil`), so its addresses are ours. Its findings come from static analysis of that
  executable, from lab runs under shadPS4, and from 52 private plaintext captures of Bungie's live servers
  (Xbox 360, build 51539). Read at commit `80fe2fc` (2026-12-09). Notes cited by file name are in its
  `notes/` folder.

Each claim below says which source it rests on. Anything we adopt needs its own trace in our runtime
before it's relied on.

## The model (GDC 2015)

- Three roles:
  - **Physics host**: one console in a bubble. It runs combat, the AI bodies, bullets and damage,
    peer to peer, Halo-style.
  - **Mission activity host**: one per fireteam, in Bungie's data centre. It runs the activity's Lua
    script and owns every private bubble.
  - **Bubble activity host**: one per public bubble instance. It runs ambient AI, chests, resource nodes
    and public events.
- **No activity script runs on the console.** This matches our finding that the client has no phase,
  script-object or encounter-script classes.
- An activity declares all its **sensors** up front: small pieces of mission-critical state such as
  "has this squad spawned, how many are alive". A story mission has fewer than 100, usually about 50.
  Only 15–20 are live in one bubble.
- **Auth state** goes down from the host and is always authoritative. **Sense state** comes back up from
  the physics host, about 10 Hz, atomically.
- Example: the script calls `squad.place()` and the auth state goes down. The physics host spawns the AI.
  Kills come back as sense state. When the count reaches 0, the script sets an objective sensor and the
  client shows the banner.
- **Reconcile**: when a new physics host is chosen, or someone enters an empty bubble, it spawns or kills
  until it matches the auth state. The normal place code is reused for this.
- A mission host may not create or change networked objects in a **public** bubble. It may still play
  dialogue, set objectives and play full-screen effects there. A mission beat inside a public bubble is
  written into that bubble's own script, gated on "a player here is on activity X".
- The real host ticks at **10 Hz**.

**Consequence for us:** the host never replicates entities. Mission state travels as sensor rows in host
message **5 `sensor_auth_update`**. Sense comes back in client message **6 `sensor_sense_update`**. Both are
in our message catalogue (findings-log, "activity host message catalogue"). The phases and script objects
that stay unbound on the client (findings-log, "mission objects in the client") are host-only objects
that the client never creates, so nothing is missing there. The Demonware/channel/replication stack is
needed for console-to-console co-op (physics peers), not for the activity host, which stays on BAP.

Correction to the external handoff `analysis/research/investment-progression-handoff.md` (v43), which is
kept verbatim: its message table lists 5 `sensor_auth_update` as "host receive". It goes the other way:
the client receives and applies it (dispatch row below).

## Rows are client references

A row is named `{group hash, type id (i8), type index (i16)}` (D1R `rows.rs`). That is exactly our client
reference id `{u32 group key, i8, i16 index}` (findings-log, "mission objects in the client"). The type ids
are the object kinds we already listed: 0x3c phase, 0x3b script object, 0x3a trigger volume, 0x1d player
trigger, 0x20 objective, 0x05 sequence, 0x06 cinematic and so on.

## Message 5 on the client (D1R, static, this executable)

Source: `ps4-56578-udt5-stamp-init-2026-11-05.md`.

| Stage | Address |
|---|---|
| Message-id table row for id 5 | `0x19104E0`; callback slot `0x19104E8` → `0x29DDF0` (dispatcher `0x299E30`) |
| Raw receive | `0x29DDF0` → `0x2408E0` (no parsing) |
| World interface | slot `+0x338` of `0x19439A0` → `0x6E8DA0` → `0xBB1C10` |
| Simulation queue | `0xBB1C10` queues element **0x13** (length at data `+0x58`, bytes from `+0x5C`); consumed in `0xBB4690` at `0xBB4797` → `0xBB1D00` → **`0x2A1C40`** |
| Frame decoder | `0x2A1C40`: gen byte, optional authority block, 32-bit stamp, then the walker |
| Entry walker | **`0x2D0CD0`**: init bit, then entries |

This matches our own trace of message 5 into queue element 0x13 (findings-log, "simulation queue map").

**Frame rules** (`0x2A1C40`, `0x2D0CD0`, `0x2A2910`):

- The gen byte must equal `world+0x1D`, and `world+0x1C` must be nonzero. Otherwise the frame is ignored.
- The stamp is stored unconditionally by `0x2A2910`, with no ordering check. It anchors two client clock
  estimates. Lower stamps aren't rejected, so a stamp that runs backwards just stalls those clocks.
- **init = 1** sets a latch at `walker+0x62C`. **init = 0** frames are ignored until the latch is set.
  World re-setup (`0x2A1310` → `0x2D04D0`) clears it; init = 0 does not.
- An entry's pending byte is cleared only when a frame carries that entry (`0x2D1050..0x2D1079`), and
  completion fails while any entry is pending.
- So the **first frame of a world must carry every row the world declares**.

**What the host sends** (D1R `rows.rs`, matched to the live captures):

1. A full list with `init = 1` at the join and at every world load: every row, each `fresh`, plus the
   authority table.
2. After that, deltas with `init = 0`: each changed row once, with its whole latest value.
3. A 6-byte heartbeat (gen, stamp, `init = 0`, no entry) after 3 s with no other frame.
4. Every frame carries a stamp counting 10 Hz ticks from the first frame.

Rows the client has no sensor client for are held back. A frame naming one is untested, and a refused
frame would lose every row in it.

Each row has an A part and/or a B part. A row must be sent in the client's shape for that record. D1R lost
every Breach trigger report while 27 squads went out without the B-presence bit (`rows.rs`, F40).

## Row images that have evidence (D1R)

Source: `ps4-56578-script-bridge-2026-11-05.md`. Offsets are into the row image. Fields marked not encoded
there are still unknown.

| Kind (type id) | Fields | Evidence there |
|---|---|---|
| lifetime (16) | state `+0`; mission-phase tuple `+4/+8/+0xC` (meaning unverified) | client readers, 52 live captures |
| cinematic (6) | start `+0` (= stamp − 1), change counter `+4`, playing `+8` | setter **`0x403140`** applies only when the counter changes; it copies the 0xD4-byte record to `+0x1AC`. Every live start was stamp − 1 |
| player trigger (29) | enabled `+0`, arming `+4` (16 bits, nonzero while enabled) | lab and live |
| squad (1) | objective ref `+0`, count `+0x2C/+0x30`, generation `+0x44` = wave + 1 (wave 0 = client default) | proven at generation 2; task, temperaments, placement, roster not known |
| player objective (32) | mode `+0` (1 incoming with the NEW MISSION banner, 3 active), nav point `+0x60`, machine `+0x4C` | lab |
| object (4) | incarnation `+0`, created `+8` | lab |
| scoreboard (15) | player row 0's stats, f32 at `+0x20 + 4 × column` (kills 0, precision 18, deaths 22) | post-game |

**Lifetime values** (live captures):

| Value | When |
|---|---|
| 1 | pregame, about 20 s after 0 |
| 3 | active; the player spawn gate accepts it |
| 4 | around each cinematic |
| 6 | results, the completion tick |
| 7 | ended, gameplay activity: 30–31 s after 6 in 36 of 39 activities (the scripts' `end_game(30)`). Opens the post-game screens and freezes the scoreboard |
| 8 | ended, cinematic-only activity: sent in the same tick as 6, with no 7 |

2 and 9 are never sent in PvE.

The Ghost revive (`pf_104_res`, group 0 index 1, a kind-6 cinematic in our reference trace) is started
through its cinematic row. Our earlier attempt with world cinematics (queue element 0x39) drove the
loading cinematics, which is a different system.

## Message 6, sense (D1R, static + captures)

Source: `ps4-sensor-sense.md`. Writer `0x2D0640`, called from `0x2D0500`. One MSB-first stream:

| Field | Width |
|---|---|
| initial flag | 1 (`!sender_state[0x62B]`) |
| generation | 8 (`sender_state+0x618`) |
| reserved | 1 (zero) |
| per entry: present bit | 1 (a zero ends the list) |
| per entry: name reference | 55 (object codec `0x2C9A80`, tag `0x808004B1`) |
| per entry: B image | variable (encoder `0x2C9D20`, decoder `0x2C9AE0`) |
| per entry: revision | 32 |
| padding | to a byte |

The sensor client record has its name at `+0`, B tag `+8`, A tag `+0xC`, revision `+0x10`, owner `+0x60`
and dirty flag `+0x67`. B tags observed in this build: kind 0x01 → `0x80800357`, 0x02 → `0x808005D9`,
0x03 → `0x80800830`, 0x04 → `0x80800387`, 0x0C → `0x80802C30`, 0x18 → `0x8080048A`, 0x1C → `0x808005C3`,
0x27 → `0x80802B18`. A squad's live-member count is B `+0x0C`, proven with a member-death control.

## Completion (D1R, live captures)

One host message 18 (`incident`) carrying incidents **965, 3235, 2937, 2009, 614** (selector 27) and one
`0x80800595` body (128 bytes, 725 bits in this build). Cinematic-only activities leave out 3235. All 55
live completions had this form.

The body holds:
- the instance word and the host id;
- the completing player (first qword of its identity);
- the activity's bundle hash, its two type hashes, the empty hash and its place hash, taken from the
  activity's manifest definition;
- constants and counters.

Incidents from the client that the host acts on: 3403 trigger, 891/1726 cinematic finished/skipped,
566/2014 player spawned, 2079 player died. Incident ids are content indices: they differ between
builds and need the 56578 incident catalogue.

## Known hazard: starting scripts during load

Placing squads while the client is still loading corrupts the character-physics deferred queue: crash at
eboot `+0x4cd7ea`, 7 of 7 runs of Fist of Crota (D1R `ps4-56578-whole-runs-2026-12-05.md`). The client's
first player sense (message 6) arrives during initial slice loading, so it isn't a safe start signal.
D1R holds the scripts back for 60 s, which is a timer, not a signal. Find the client's real
end-of-load state in the binary instead of copying the timer.

## The mission scripts

The client has no mission logic. Our options for what drives the rows:

1. **Bungie's compiled scripts in the retail packages.** The lost handoff v44 found 350,894 compiled
   script fragments across 60 activity families, in a customised Lua 5.1 bytecode (format 14). This is
   the faithful route: decode them in `tools/` and run them.
2. **Blam Network's BullShcript** (VM, host runtime and decompiler for this bytecode, MIT) and
   **Fukugen Daihon** (restored scripts, 380 files for build 56578; no licence; partly decompiled from the
   leaked Xbox 360 alpha). D1 Reimagined runs these in a Node sidecar. Both are in Blam Network's `tiger`
   repo, which has not been public since 2026-11-22. Availability: [related-projects.md](related-projects.md).
3. **Scripts written by hand from the content rows** plus observed order: what D1R did for A Guardian
   Rises (`ps4/scripts/56578/act_cosmo_m0_highway/README.md` there). Not faithful; a placeholder at best.

Known BullShcript defect (D1R PR #327): member lookup by 32-bit FNV-1 hash accepts a collision.
`…sq_hive_entrance_thrall01.place[0]` and `amb_smpl_fallen_command01._trigger_volume` both hash to
`0xB2BD1A98`, so `place` resolves to a trigger-volume row.

## Where our host differs from the live host

Checked on 2026-12-10 against `backend/src/ah.rs` at that date. "Live" is what D1 Reimagined's notes report from
their captures (`d1-live-captures-2026-11-05.md`, `ps4-56578-public-instances-2026-11-05.md`,
`ps4-56578-public-bubble-join-2026-11-06.md`).

| Area | Live host | Ours | State |
|---|---|---|---|
| Sensor rows (message 5) | 569 frames in A Guardian Rises: authority table about 0.5 s after the join, the full row list, deltas, heartbeats | none sent | **open; this is why no mission runs** |
| Sense (message 6) | read: squad counts, trigger hits, the player record | logged as unhandled | open |
| Mission script | runs on the host and drives the rows | none | open |
| Start region | the first phase's slice set (the prologue: 113), or for a patrol a public region (Cosmodrome: 56) | was the bubble's base set, and 0 for anything without phases | fixed for patrols and the Tower (`capture_start`); a private phase set still starts in its base set until the cinematic row exists (stand-in, `Scenario::mission_start`) |
| Region record `+4` | 1 for a public region, 0 for a private one | was always 0 | fixed (`public_regions`) |
| Region record `+0x19` | set about 10 s after a public region is published, cleared when the player leaves | always set | open; the client only reads it as the ambassador of a public region |
| Public instance's membership | no region record at all | carried the mission host's table | fixed |
| Public instance's start region | the region it hosts | 0 | fixed (the region its starter was heading for) |
| Several public regions | one record and session per region, all kept | one session per mission host | fixed |
| Entity-slot handover | answers the client's 25 with 23 and its 26 with 24, one shared counter; also sends 23 unprompted | 25 and 26 unanswered | open; cost unknown |
| Entity indices | 500 per peer slot | 256 per slot of a 4,096 pool | open; not known to matter |
| Instance and globals (messages 1, 2) | re-sent after trigger reports (53 each in A Guardian Rises) | sent once at the join | open; follows from the script |
| Incidents (message 18) | join incident, authority changes, the completion chain | none sent; the client's are logged as unhandled | open |

Our own finding on zone switches ([findings-log.md](findings-log.md), "moving between zones") agrees with their
reading of the region records: the mission host copies what the client reports in message 21.

## In the backend (`backend/src/sensor.rs`)

Built, unit-tested, **not yet run against the game**:

- The message 5 encoder, written from our own pseudocode of `0x2A1C40` and the walker `0x2D0CD0`
  (layout in the module's doc). Row images go through the same descriptor codec as investment
  messages (`invest.rs`): `0x2C9AE0` reads a present bit, then `0x2C8340` → `0x101EB30`, the
  reader the investment codec mirrors. No authority block is sent: a row whose owner (+0x60) is
  still the client's initial `0xFFFFFFFF` accepts entries (`> 0x7F`).
- The row table: the full list (`init = 1`) once a second until the client's first sense frame
  shows its world is set up, then deltas and 3 s heartbeats, stamps at 10 Hz.
- The world's declared rows come from the world tables (bundles per slice set and the activity's
  bundle). For A Guardian Rises at slice set 113 the derivation gives exactly the client's own
  24-row list (test `prologue_rows_match_the_client`). The tables are D1 Reimagined's generated
  ones, read at run time from `third_party/` (or `data/worlds` beside the exe in the packaged
  build); generating them ourselves from the packages is still to do.
- Tested against the running game (findings-log, 2026-12-10): the client takes the frames, binds
  the rows at physics_join (the backend sends the full list again at the client's first sense,
  which arrives then), every declared row now goes out (the ones without a layout as fresh,
  image absent, which clears their pending flag), and the full list carries the live join
  authority grant. The lifetime value is decoded but not yet applied: the walker's apply loop
  never reaches 0x2D2F30, so the game still reads no lifetime from the host.
- Only the lifetime row (kind 16, `0x808008A3`) is written so far. Rows of other kinds are held
  back until their layout and defaults are established: a wrong tag would make the client misread
  every entry after it in the frame. They stay pending, so completion can't happen yet.
- Lifetime: pregame (1) at the join, active (3) when the client sends a sense frame with entries
  after its first one. That readiness rule is a stand-in, the same one D1 Reimagined uses; the
  live host copied the player bundle's sense into its auth about 0.6 s after the first senses.
- World generation (+0x1D) is sent as 0, as read from the client by D1 Reimagined; our runtime
  has not read it yet. A wrong value makes the client ignore every frame (log: no first sense).

## Plan for `backend/src/ah.rs`

1. **Row table**: the world's declared rows, keyed by client reference. Send the full list (`init = 1`)
   at join and world load, then deltas and heartbeats on a 10 Hz stamp. Encode the rows with our own
   bitstream codec (`invest.rs`), not by calling the client's.
2. **Lifetime and cinematic rows**: enough for the prologue's revive and a lifetime of 3, so the
   original intro plays instead of the ambient spawn.
3. **Decode message 6**: squad alive counts, trigger hits.
4. **Squad and objective rows**: the game's own spawn code places enemies.
5. **Completion**: the message 18 chain above.
6. **Script runtime**: option 1 above. Until it exists, the host drives the rows directly, and every such
   step is marked as a stand-in.
