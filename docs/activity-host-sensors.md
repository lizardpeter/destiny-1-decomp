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
| lifetime (16) | state `+0`; the running phase: its index `+4`, name hash `+8`, bubble `+0xC`; rules it changes `+0x10`; where players come back `+0x4C8/+0x4CC` | client readers, 52 live captures; [mission-scripts.md](mission-scripts.md), "Wipes and respawn points" |
| cinematic (6) | start `+0` (= stamp − 1), change counter `+4`, playing `+8` | setter **`0x403140`** applies only when the counter changes; it copies the 0xD4-byte record to `+0x1AC`. Every live start was stamp − 1 |
| player trigger (29) | enabled `+0`, arming `+4` (16 bits, nonzero while enabled) | lab and live |
| squad (1) | objective ref `+0`, count `+0x2C/+0x30`, generation `+0x44` = wave + 1 (wave 0 = client default) | proven at generation 2; the cells, counts, objective and task are worked out since: [mission-scripts.md](mission-scripts.md), "Squads" |
| named member (2) | generation `+0`, disposal `+4`, spawn mode `+5`, enabled `+6`, command script `+0xB0`, drop `+0x8C0` | [mission-scripts.md](mission-scripts.md), "Named members and carriers" |
| player objective (32) | mode `+0` (1 incoming with the NEW MISSION banner, 3 active), nav point `+0x60`, its **bubble** `+0x4C` (D1R sends the machine id), count `+0x30`, total `+0x34` | lab; the client's readers: [mission-scripts.md](mission-scripts.md), "Waypoints and the progress counter" |
| object (4) | incarnation `+0`, created `+8` | lab |
| hard-wipe globals (34) | darkness zone `+0`, countdown from `+4` | [mission-scripts.md](mission-scripts.md), "Wipes and respawn points" |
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
0x27 → `0x80802B18`. A squad's B `+0x0C` was taken for its live-member count
(a member's death lowers it); it counts the members in the squad's present firing area (docs/mission-scripts.md,
"Squads that seem to vanish").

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

**The backend's rows spawn the player in A Guardian Rises** (findings-log, 2026-12-10, second
entry): the lifetime goes 1 -> 3, the spawn gate opens and the Guardian is in the Cosmodrome with
the native spawn stand-ins (task 9, the fireteam publish) off.

- The message 5 encoder, written from our own pseudocode of `0x2A1C40` and the walker `0x2D0CD0`
  (layout in the module's doc). Row images go through the same descriptor codec as investment
  messages (`invest.rs`).
- The row table: the full list (`init = 1`) once a second until the client's first sense, the
  full list once more at that sense (the client binds its rows at physics_join, when that sense
  arrives), then deltas and 3 s heartbeats, stamps at 10 Hz. Full lists carry the live join
  authority grant (blocks 0..bubbles-1 and 64 to the client's machine id).
- **Every row the client holds must be named**, or nothing is applied (0x2D1600). Rows without a
  known layout go out fresh with the image absent: the client's default value.
- **A default is not the idle value.** Rows written with the live hosts' images:
  - lifetime `0x808008A3`: the state plus +1 -1, +2 true, no ids at +4/+8/+0xC, the tail id and
    hash, +0x4D8 -1, an empty name ref at +0x4DC and an empty hash at +0x4E4. With only the state
    set (the rest zero) the gate opens but the player never gets a unit;
  - player bundle `0x808022A5` (the mission's players[0], activity group kind 12 index 5): the
    character id byte-reversed at +0x40 and the task-9 (+8) and gate (+9) bytes set, so the
    spawner links the player to it (0x1195F0);
  - the player bundle's 0x80802619 block (+0x10..+0x3F, the team at +0x38) is taken from the
    client's own sense of the row (message 6, decoded where the rows' B types are known): the
    spawn gate needs A +0x38 to equal the player's team (-1 in story missions, 0 in the Tower);
  - cinematic `0x8080254D`: {0, 2, false, false, no row, -1}; player trigger `0x80800463`:
    enabled, arming 0 (the client's zero trigger is disabled).
- The declared rows come from the world tables (D1 Reimagined's generated ones, read at run time),
  **for the slice set the instance actually starts the client in** (`Instance::start_region`), not
  the tables' start. They differ for story missions: Bungie's host started A Guardian Rises in 113
  (the revive's phase set), ours starts it in 112 (`Scenario::mission_start`) until the revive
  cinematic is driven. The 99 rows the client held were 112's: the tables give all 99 for 112 (plus
  40 the client had not bound yet, which are named harmlessly: the walker skips names it does not
  hold). The earlier "24 rows vs 99" was rows for 113 against a client in 112.
- When the client reports loading a slice set (message 21's region report), that set's rows are
  added (`RowTable::declare`) and full lists go out once a second for 20 s, so each new row is named
  after the client binds it.
- The bundle table is ours now: `tools/packages/sensor_bundles.py` reads every activity bundle
  (class 0x8080076E: group at +0x0C, lookup groups at +0x30, each lookup's host definition with
  the sensor head {bundle, type, index, slice set, authority, hash, B schema, A schema}) into
  `analysis/ps4-0133/worlds/bundles.tsv`. It reproduces D1 Reimagined's table line for line for all
  1,575 bundles that declare clients; the other 117 bundles (0x80CB905A, 0x80CB905B among them)
  declare none, so nothing was missing from that table. Activities, worlds and slice sets still come
  from D1 Reimagined's tables.
- `D1B_SENSOR_CLIENTS=<file>` (research) still replaces the derived list with one read from the
  client (`GROUP KIND INDEX HAS_A HAS_B` per line, e.g. from `D1_TRACE_PENDING_ALL`).
- Which lifetime: the activity's own group's kind-16 row. The world's global bundle (0x4786C0E0) declares one too, which the
  client does not read; it was taken wherever its group sorts first, and nobody spawned on Mars or Venus (B0382).
- Lifetime: pregame (1) at the join, active (3) when the client sends a sense frame with entries
  after its first one (D1 Reimagined's readiness rule; the live host copied the player bundle's
  sense into its auth about 0.6 s after the first senses).
- World generation (+0x1D) is sent as 0; it is taken.
- Client incidents (message 18): a 5-bit count, then per incident a 12-bit index, a list flag and
  a 9-bit body length (D1 Reimagined's reading). The host logs them and acts on cinematic
  finished/skipped (891/1726). In the world the client reports a player trigger (3403) about
  every second while it stands in a trigger volume, and 566 when the player spawns.
- The revive (P0032): the instance starts in the phase set (113);
  at the player's readiness the host plays the set's cinematics in name order (992BB471/6/1, the
  overhead shot of the car graveyard, then /6/2), each on the client's 891 for the one before.
  The cinematic value: +0 the start stamp (frame stamp - 1 while playing, else 0), +4 a counter
  advancing on every start and stop, +8 playing. Then the membership's group slice-set request
  (region table +0x21C8, 0x80800BF9 {u3 state, {u8, i10 slice set, u32 hash}}) asks for 112:
  state 1, 3 when the client's report shows 112 as its target, dropped when it is current.
- Completion: `Host::complete` in ah.rs sets the lifetime to results (6) and calls
  `rewards::activity_event(Completed { activity })`, on the mission host only (a patrol's player
  is also in the region's public instance, whose host has a lifetime of its own; completing both
  paid twice). Nothing calls it yet but the research switch `D1B_COMPLETE_AFTER=<seconds>` (from
  the lifetime going active); the scripts will. The live completion message 18 is not sent yet.
- Kills: the client reports its player's own as an incident chain (message 18), and a squad's dead and
  living in its senses (message 6): [mission-scripts.md](mission-scripts.md), "Kills" and "Squads".
- Types the schema lacked: 24 child types referenced by known layouts were missing from
  `backend/data/investment_schema.json` (among them `0x80804D0F`, inside the cinematic). They are
  decoded from the descriptors in eboot.bin (meta `0x8080_0050 0x8080_010A`, tag at +0x10, size
  +0x14, array count +0x20, 0x28-byte member records from +0x28: offset, kind (+0x100 = presence
  bit), child, bias, bits, p2). The same decoder reproduces 3,932 of the 3,946 layouts already in
  the schema exactly (the rest differ only in kind 11's unused range word); six of the 24 have no
  descriptor and are kept opaque.

## Plan for `backend/src/ah.rs`

1. **Row table**: the world's declared rows, keyed by client reference. Send the full list (`init = 1`)
   at join and world load, then deltas and heartbeats on a 10 Hz stamp. Encode the rows with our own
   bitstream codec (`invest.rs`), not by calling the client's.
2. **Lifetime and cinematic rows**: done for the spawn (above). Still to do: the cinematic rows
   driven by the script, so the original revive plays instead of the ambient spawn.
3. **Decode message 6**: done for squads (alive and dead counts).
4. **Squad and objective rows**: done; the game's own spawn code places enemies ([mission-scripts.md](mission-scripts.md)).
5. **Completion**: the message 18 chain above.
6. **Script runtime**: option 1 above. Until it exists, the host drives the rows directly, and every such
   step is marked as a stand-in.
