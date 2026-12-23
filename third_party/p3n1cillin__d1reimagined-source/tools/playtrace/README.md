<!-- SPDX-FileCopyrightText: Copyright 2026 D1 Reimagined contributors -->
<!-- SPDX-License-Identifier: GPL-2.0-or-later -->

# playtrace

Readers for `d1-playtrace` v1 files, the per-session recording the emulator fork writes when
`D1_PLAYTRACE=<path>` is set. Standard library only, Python 3.10+. Tester traces are private data:
never commit one; the tests build synthetic traces.

Run from the repository root:

```sh
python -m tools.playtrace summary <file> [--json]
python -m tools.playtrace waypoints <file> --min-dist 2.0 [--segment <state name or index>] [--json]
python -m tools.playtrace compare <file1> <file2> ... [--json]
python -m tools.playtrace route <file> --out <file.json> [--segment NAME|INDEX] [--route N] [--from-t MS --to-t MS] [--min-dist 2.0]
python -m tools.playtrace harvest <reports_dir> <corpus_dir>
python -m tools.playtrace best <corpus_dir> --near X,Y,Z [--radius 30] [--top 10] [--json]
```

- **summary**: duration, samples, effective rate, how it ended (stop kind, or truncated when the last
  line was cut off), states with timestamps, per-segment time and distance, hitches (gap events,
  frames over 100 ms), shaders over 50 ms, crash lines, and the input mix (pad, keyboard and mouse,
  or mixed). Distance sums 3D steps between consecutive readable positions; a step over 50 m in one
  sample, or the first position after a `teleport` event, is excluded and counted as a jump or
  teleport. A segment runs from one `state` event to the next (`(start)` before the first one,
  `(all)` when the trace has no state events).
- **waypoints**: x y z yaw t (ms) and a route number. A point is kept when it is at least
  `--min-dist` metres from the last kept one. A new route starts after unreadable positions, a jump
  or a teleport. `--segment` takes a state name (every occurrence) or a segment index from `summary`.
- **compare**: segments are matched by state name and occurrence number, and only those present in
  every file are compared. Per segment: `best` is the fastest, `fast` is within 10% of the best,
  `slow` is the slowest (more than 10% off), `mid` is anything between. A run that is best on some
  segment and slow on another is `mixed` overall; otherwise the overall label comes from the total
  time over the play segments. Play segments are the common `activity:in_world` ones (menus and
  Orbit waiting are left out of the overall); with none in common, every common segment is used and
  the output says so. `--all-segments` always uses every common segment. Runs with equal totals
  share a rank. In `summary`, `t_backwards` counts times `t` went back by more than 1 s (first line
  number given), and the duration is taken from the last `t`.
- **route**: writes the walker's route format, a JSON list of `[x, y, z]` (see `missions/routes/`),
  from the same thinned points as `waypoints`, so it splits at jumps, teleports and unreadable gaps
  in the same places. One route writes `--out` as given; several write `<stem>-<n>.json` and print
  each file's point count, start, end, length (metres), duration and t window. `--route N` writes
  only sub-route N (numbered as in `waypoints`, within the selection). The last position of each
  sub-route is always kept, and stale `<stem>-N.json` files from an earlier run are removed. `--from-t` / `--to-t` keep
  only samples in a time window (ms), e.g. the one `best` prints. `--segment` takes a state name
  (every occurrence, each its own sub-route) or one segment index from `summary`.
- **harvest**: scans `<reports_dir>/R-*/files/*.zip` and copies only members named `playtrace.txt`
  to `<corpus_dir>/<sha256[:12]>.txt`, deduplicated by content (several reports can carry the same
  trace). The zip is untrusted: the member path is never used for output, `..` and absolute names
  and symlinks are skipped, one member is capped at 512 MB (also while streaming), nothing is
  executed. `index.json` lists per trace its report ids, build, emulator, `start_utc`, duration,
  how it ended, crash lines, its `activity:in_world` segments (index, start, time, distance) and the
  input mix. Running it again adds new traces and merges report ids.
- **best**: over a corpus, finds `activity:in_world` stretches (no jump, teleport or state change
  inside) that pass within `--radius` metres (default 30) of a point, and ranks them by time from the
  first sample inside the radius to the last, fastest first, with the path length between. It prints
  the trace id, segment, and the `from_ms`/`to_ms` window for `route --from-t/--to-t`. A stretch
  needs at least two samples in the radius. Write a negative coordinate as `--near=-5,0,0`.

A truncated last line (a crash mid-write) is dropped and reported, never an error. Unknown `#` lines,
line types and `E` kinds are ignored. A file whose first line is not `# d1-playtrace 1` is rejected.

## Recordings and replay

**Recordings are private tester data (the trace has the tester's positions and key presses): keep them
outside the repository and never commit one.** The tests build synthetic reports.

A **recording** is a folder: `playtrace.txt`, `phases.tsv` (`utc`, `phase`, `name`, `region`, from the VPS
activity-host log's `script bridge: <activity> mission phase N "name" (region ...)` lines) and `meta.json`
(`activity`, `activity_id`, `world`, `build`, `set_id`, `trace_start_utc`, `trace_id`, `duration_s`,
`phases_reached`; no tester key or install data). Phase times map onto the trace clock with the trace
header's `start_utc`, corrected by `meta.clock_offset_s`: the server time of the "incident N reported by the
client" line nearest the trace's first `activity:in_world` state (within 300 s of it, and after the latest
phase-0 line of that activity, never an earlier activity's) minus that state's client time. The phase-0 line is not the anchor, because the host starts the script while the client is still
loading. An offset over 300 s is ignored (`clock_anchor` says why), and one over 2 s adds `clock_warning` and
prints a warning. `phases.tsv` and `activity` cover only the phases inside the trace's time window.

```sh
python -m tools.playtrace recording <report_dir_or_client_zip> --out <dir>
python -m tools.playtrace recordings <auto_dir> --out <dir> [--activity N|NAME] [--limit N]
python -m tools.playtrace replay <recording> [--from-phase N] [--dry-run] [--raw] [--keys pc|lab]
```

- **recording**: reads a report (`meta.json` + `files/<client zip>` + `files/server-logs.tar.gz`). The set is
  `meta.relay_session` when present, else any set in the tar; the trace is the one whose time window holds
  phase lines. Archives are untrusted: members are read into memory under a size cap, never extracted by
  name, links and `..` or absolute names are skipped, only `playtrace.txt`, `activity-host.log` and
  `set.log` are read.
- **Limits**: one report may make `recording` read 768 MB of archive members in total (traces and logs
  together; the size of every tar member passed over counts too); when the report has its `relay_session` directory only that set's logs are read.
- **recordings**: one recording per report with both a playtrace and a phase timeline, at
  `<dir>/<report id>/`, plus `<dir>/index.json`, and a printed index (activity, world, phases reached,
  duration, trace id). Reports lacking either are counted as skipped. Use `--limit` while the lab disk is busy.
- **replay --dry-run** prints the plan as JSON lines: a `plan` line, then per phase a `segment` line and its
  `route`, `action` and `combat` lines. A phase's window is its start to the next phase's start. `route`
  is thinned like `route` above, split at jumps, teleports and gaps. `action` is a button edge:
  name, `t_offset_ms` into the phase, x y z yaw at the press, `hold_ms`, `in_combat`. `combat` is a window
  where fire or aim is held (windows closer than 1.5 s merge), marked `open-loop replay`, with the raw
  stick/trigger stream (`--raw` prints it). Only samples in `activity:in_world` count.
- **Button bits** in `btn` are the pad mask of the fork's `OrbisPadButtonDataOffset` (`src/core/libraries/pad/pad.h`:
  L3 0x2, R3 0x4, Options 0x8, L2 0x100, R2 0x200, L1 0x400, R1 0x800, Triangle 0x1000, Circle 0x2000, Cross
  0x4000, Square 0x8000, TouchPad 0x100000); `act` bits are in the fork's `d1/PLAYTRACE.md`. Action names
  follow the fork's `d1/PC-CONTROLS.md`: cross jump, L3 sprint, circle crouch, square reload (tap) or
  interact (held 500 ms or more), R1 melee, L1 grenade, L1+R1 super, triangle weapon swap (tap) or heavy
  (held), touchpad ghost, options. The 500 ms and 1.5 s cut-offs are tuning, not game data.
- **Live mode** (no `--dry-run`) needs the lab: it walks each route with `tools/ps4_setup/d1-walk.py`
  (`--native-unit --memory-facing --post`), and at each action's position turns to the recorded yaw and
  posts the key (`d1_keys` names: `--keys pc` is the release layout, numpad face buttons; `--keys lab` is
  d1-pad.ps1's Q/U/E/O). Sprint and crouch are walk states: the key is held for the route legs where the tester held it, never as a
  blocking press. A button held across a phase boundary is one press: the first phase's action has
  `continues`, the next one `continuation` (no new press at the phase start). Combat windows replay movement and
  buttons open loop in 250 ms slices, with fire and aim held while the stream holds them. `--max-minutes N` stops
  the run; Ctrl-C, a stop or an error releases every held key and mouse button. A missing emulator window is
  reported as one clear message. Between
  phases it waits until the client is near the next phase's first route point, or times out. `--keys pc`
  posts sprint (Left Shift), crouch (Left Ctrl) and fire/aim (the mouse buttons, at the window centre) through
  `d1_keys`; a button with no key in the chosen map is skipped with a log line. Mouse look is not posted. The
  trace has no pitch and enemies are not deterministic, so aim and fights are not reproduced. The trace yaw
  is assumed to share `d1-walk`'s facing convention; `--yaw-offset` corrects it. Live mode has not been run;
  whether the game takes posted mouse-button messages (SDL mouse focus) is unproven.
