# CLAUDE.md - the execution box

This is `203.0.113.84` (the execution box): the **execution** half of the Destiny 1 PS4 preservation project.
The consoles, the capture rig, the patch estate (`psn-acquisition/` - downloaders, manifests,
and the EU/US PKG chains), the dumps, and the shadPS4 vehicle live here. The pre-execution
research dossier is retired to `historicaldocs/destiny1/` (untracked); third-party material -
Bungie patch notes, external checkouts, talk page-saves - lives in `external/` (untracked).

**This is a preservation project on owned media.** The goal is to keep a game that depended on
retired online services playable, by writing a server that answers what the client asks for. The
work is: observe what the client needs, build it, serve it, verify it.

Governing question - never start from "implement PSN," start from:
> **What is the next observable condition the client refuses to proceed without?**

---

# 🎉 WHERE WE ARE - a Guardian is in-world, rendered (2026-08-11)

⇒ **`design/GUARDIAN-IN-WORLD.md`** is the current spine. Read it and `status/TODO.md` first.

A type-9 biped stands in `pvp_moonbase` (activity 407) with the Ghost out. **First time in project
history.** The boot ladder walks `orbit → 28…36` cleanly and reproducibly.

**What is genuinely SERVED (real, on the wire):**
* The Activity Host membership response sets the **simulation-occupancy mask `+0x5028`** and echoes
  the member fireteam id, so the client builds its own **player record**.
  ⇒ `design/player-in-world.md` (provenance: `historicaldocs/design/player-in-world-membership-fix.md`)
* The **hybrid family-0 fixture** (`d1-oracle character build-peer --no-equip --no-emblem` →
  `capture-rig/rosters-f0-hybrid/`) clears **rung-34 task 7 naturally** (done mask `0x17F → 0x1FF`,
  no poke) and installs the character definition.
* The **geared estate is delivered and resident** (families 3/4: level 40, all 13 items, at
  replication state 3 in the live client) - the "never delivered" claim was a census artifact,
  retracted. ⇒ `status/TODO.md` head, `design/geared-visuals-run-1.md` §7.
* ⭐ NEW: the **activity-lifetime phase byte (`+0x1AC`) is a wire field and the server now emits
  it** - AH udt-5 `sensor_auth_update`, armed by `D1_AH_SENSOR_PHASE`, the full chain executed
  offline on a clean snapshot (`d1-replay controls` 20/20). **Not yet proven in a live run.**
  ⇒ `design/activity-lifetime-state.md`.

**What is still SYNTHETIC (disposable, must be earned back onto the wire):** a forced done-mask, two
in-memory code patches, and a spawn poke. Recipe and honest provenance in `design/GUARDIAN-IN-WORLD.md`.

**The queue, in order:** live-run the udt-5 phase serving to clear tasks 9/10 on the wire (then drop
both code patches) → possession/control (the Guardian stands but does not walk) → framerate (6-7 fps
in-game) → mission/enemy/objective layer.

---

## Read this first, every session: `status/`

| Read | For |
|---|---|
| **`status/TODO.md`** | **The queue.** What to do next, ranked. |
| **`status/MAP.md`** | How every piece fits: the two-client architecture, the three server layers, where docs live. |
| **`status/LESSONS.md`** | **Mistakes and traps already paid for.** Read before debugging anything that produces *no output* - several failure modes here are silent by design. |
| `status/ROADMAP.md` | How far is left, honestly sized. |
| `status/server.md` | Layer A - the server we wrote, the wire format, the gate ledger. |
| `status/shadps4.md` | Emulator client - what boots, what breaks, what's pinned. |
| `status/harness.md` | The run/observe/pull apparatus. |
| `status/cfw-console.md` | The CFW console - state and standing safety rules. |

Each is deliberately short: a one-line state, what's going on, pinned facts, a `Next` checklist.
**Update the status doc in the same turn as the work** - the one-line state at the top must never be
stale. Deep evidence goes in a `design/` artifact that `status/` links to.

**Where knowledge lives (restructured 2026-08-11):** `design/` is **15 thematic reference docs**
plus the frontier docs - the full map is `status/MAP.md` "Where the docs live". Each thematic doc
ends with a **Dead claims** section; a claim listed there is retracted even if some old text still
asserts it. Everything superseded is preserved verbatim, untracked, in **`historicaldocs/`**
(`INDEX.md` in each subdir explains every move); provenance citations point there on purpose.

---

## The tools - ask them, don't re-derive their answers

**Everything below already exists and has controls. Use it before writing anything new.** The single
most expensive recurring mistake in this project is rebuilding something the tree already had.

### Live client
| tool | answers |
|---|---|
| **`capture-rig/d1guest.py read \| poke`** | *what is this value right now?* Reads and writes live client memory. |
| **`d1-live watch`** | *which instruction touched this address, at the instant it did?* Hardware watchpoints. `--rw exec` needs `--len 1`. |
| **`capture-rig/session-params.py`** | the activity-launch seam. `--launch-poke --activity-id N` leaves orbit. |
| **`d1-harness pad run`** | a virtual gamepad on `/dev/uinput`. **Start it before the run** (udev hotplug is netns-scoped). Two instances need distinct `--product` ids or SDL sees one device. The Python original still exists as the parity control until the Rust pad has driven a live boot. |

### Offline
| tool | answers |
|---|---|
| **`d1-replay`** | run the client's own code against a captured snapshot - `capture`, `read`, `replay`, `search`, `controls`. |
| **`d1-oracle`** | build objects through the client's own codecs (characters, profiles, inventory, rosters, Activity Host messages). **This is how fixtures are made.** |
| **`d1-eboot`** | structured questions about the shipped binary: `segments`, `descriptors`, `xref`, `field-xref`, `atlas`, `strings`, `imports`, `controls`. |
| **`capture-rig/eboot-atlas.py --addr 0xNNN`** | *what is this function?* Names 14,676 of 35,834 functions from `eboot-atlas.tsv`. **Ask this before searching `design/`.** |
| **`capture-rig/pcap-summary.py`, `zeek-logs.py`** | what a capture contains, and what changed between two captures. |
| **`d1-pkg`** | the `.pkg` estate: headers, entries, and `manifest` - regenerates the served (gitignored) `capture-rig/manifests/full_en.bin` **byte for byte**, sha256-pinned by `d1-pkg controls`. |

⭐ **State the question before picking the tool.** `xref` answers *"who touches this address"*;
`field-xref` answers *"who touches `object + offset`"*; `d1-live watch` answers *"who touched it just
now"*. The wrong one returns a clean, confident answer to a different question.

⭐ **Run the tool's `controls` subcommand before citing its output.** `d1-eboot controls`,
`d1-live controls`, `d1-replay controls <snap>`, `d1-oracle … controls`. **Exit 2 means the output
may not be cited.**

### Building new tools
**A reusable tool is a Rust tool.** Python is for prototyping. The moment an instrument is
load-bearing - anything another session will run, cite, or depend on - it belongs in the `d1-server`
cargo workspace as a crate or subcommand, with its controls as `#[test]`s *and* a `controls`
subcommand that exits 2 on failure. Do not add a new Python reader for something a crate already
covers; extend the crate.

⚠ Whole-workspace `cargo build --release` and `-p <crate>` produce **different binaries** (feature
unification). This has cost a session before.

---

## How to launch the game

```sh
# 1. THE PAD, FIRST. udev hotplug is network-namespaced, so a pad created after the emulator enters
#    the namespace is never announced to it.
d1-server/target/release/d1-harness pad run --fifo /tmp/d1pad &

# 2. The run. run-boot.sh is the ONLY launcher that pins the known-good environment, and it prints
#    every setting at startup - read that block, it is the run's provenance.
SHADPS4_BIN=~/dev/shadPS4-d1trace/build-d1trace/shadps4 \
    capture-rig/run-boot.sh <RUN-NAME>
```

To reach the current in-world state, add:
```sh
D1_ANSWER_FAMILIES=0,2 D1_ACTIVITY_HOST=1 D1_AH_BIND_PORT=4110 \
D1_ROSTER_DIR=$PWD/capture-rig/rosters-f0-hybrid OPERATOR_PAD=1
```

**Display knobs:** `D1_X11=1` runs under XWayland (more responsive); `D1_RENDERDOC=1` adds the
frame-capture layer and implies `D1_X11`. Both must be set **at launch** - a running client cannot be
retrofitted. Resolution via `capture-rig/emu-display.sh 1920 1080` (refuses while shadPS4 is running,
because shadPS4 rewrites its config on exit).

**Things that have cost runs:**
* ⛔ **Sweep stale servers before launching, and only when no run is live.** Every run leaks a
  `shadnet-server` and a `d1-responder` into its dead namespace. With a client up, the only safe test
  is namespace identity - compare `readlink /proc/<pid>/ns/net` against the emulator's.
* ⛔ **`pkill -f` matches the shell that issued it**, killing your own script mid-run and producing a
  plausible partial result. Always use a character class: `pkill -9 -f "release/[d]1-responder"`.
  Kill and start in separate invocations.
* ⚠ **`pgrep -x shadps4` matches nothing** - the process name is `shadPS4:Main`. Use
  `pgrep -f "[s]hadps4 -p "`.
* ⚠ Without `D1_MANIFEST_FILE` the client dies ~90 s in with a misleading `failed to load
  bootstrap_patchable`. `run-boot.sh` pins it; `run-signon-experiment.sh` refuses to start without it.
* ⚠ `error.inactivity_timed_out` ends in-world sessions. Stick movement delays it; button presses do
  not defeat it.
* ⚠ An activity attempt costs a **poke, not a boot** - failures recover to orbit. The Activity Host
  also hot-swaps without rebooting the client.
* ⭐ **The client uploads its own crash report.** Our responder saves it to
  `runs/<run>/uploads/ticket_drop-*.bin`; inside is `crash_info.txt` with the stack, the halt line and
  the bootflow state. **Read it before theorising.**

---

## Skills - invoke these rather than re-deriving them

| skill | when |
|---|---|
| **`boot-run`** | driving a run end to end. |
| **`queuez-debug`** | the client boots fine and the screen is inert - you delivered an object and nothing changed. |
| **`native-oracle`** | running the client's own codecs instead of reimplementing them. |
| **`runtime-probe`** | you need to know which branch the live client took. |

---

## How work is done here

* **Search the tree before building.** Repeatedly, the fix was *already written and merely unwired*.
  Ask the atlas, grep `design/`, check for an existing flag - before concluding a capability is missing.
* **Every scan needs a positive control, in the same window.** A result with no control that fired is
  not a measurement. A control in an *adjacent* window is a control for a different experiment.
* **Update the doc in the same turn as the work.** A finding that exists only in chat does not exist.
* **Retract loudly and in place.** Put a banner on the doc that asserted the wrong thing; a retraction
  recorded only elsewhere will be re-asserted by the next reader.
* **Poke to identify a gate; never to satisfy one.** Anything written into a live client makes
  everything downstream `synthetic_ancestor`. A poke is a probe; **the deliverable is server code.**
* **Report the crash in the same breath as the advance.** Both happened; say both.
* **Stage commits by dependency, not by authorship.** Committing "just the files I touched" left HEAD
  not compiling. After a partial commit:
  `git worktree add --detach /tmp/hc HEAD && (cd /tmp/hc/d1-server && cargo build --release)`.
  A green working tree is **not** evidence that HEAD builds.
* ⚠ `grep` here is `ugrep` and mishandles `--`; prefer Python for parsing.

---

## Non-negotiables

* **This project ships under a pseudonymous identity.** Use the project handle (`AKnumbers`; the
  repo git config already pins it) in anything that could be published - commits, branches, docs,
  code comments, log lines. In tracked files: no personal names, emails or handles, no MAC
  addresses, no key material, no absolute home paths (`~` or repo-relative), and **no em/en dashes
  anywhere - plain hyphens only** (operator style rule; the snapshot verifier enforces all of
  this and fails closed).
* **`main` and its history never go public.** The only public artifact is the **`public-snapshot`
  branch** built and verified by `publish/make-public-snapshot.sh` (fresh single-commit history);
  the push itself is operator-only, to a separate public project. Derived bulk output never ships:
  **the generators ship, their output does not.** ⇒ `status/PUBLIC-PUSH-PLAN.md`.
* **The CFW console must never reach the internet.** A firmware update past **13.00** is
  irreversible. Containment is by topology (isolated segment, forward-drop, `ip_forward=0`), asserted
  with `sudo capture-rig/rig-mode.sh status` - not by a console setting and not by DNS tricks.
  ⭐ That assertion is real: **exit 0 = CONTAINED, 1 = LIVE, 2 = INDETERMINATE**, and cannot-tell is
  the worst code rather than a pass (it exited 0 for everything until 2026-08-11). Run it under
  `sudo` or it cannot read the guard and will correctly refuse to assert.
* **Every emulator run goes through a containment launcher that refuses to start if it cannot prove
  isolation.** In-game network settings are *not* containment; the launcher closes the real holes.
  ⚠ **Corrected 2026-08-11, this line used to name the wrong file.** The canonical path is
  `run-boot.sh` → **`run-signon-experiment.sh`** (line 410), which implements the containment itself:
  `unshare -rnm`, `resolv.conf` to 127.0.0.1, nss `resolve` stripped, hosts redirect, and an
  in-namespace reachability ABORT before anything runs. **`run-contained-emulator.sh` is a second,
  drifted implementation that nothing execs** (verified repo-wide; the remaining references are
  prose). Its DNS assertion tests a different host, it lacks the hosts redirect and the manifest
  refusal, and its own launch line omits `-p`, so the emulator it starts matches no `[s]hadps4 -p `
  guard anywhere. ⇒ `design/capture-rig-audit.md`. Until one of them is retired, **verify the one
  you are actually running**.
* **Licensing.** `d1-server` is GPL-2.0-or-later, and the **"or later" is load-bearing** - it is what
  lets us take GPL-3.0 material. **AGPL-3.0 and unlicensed prior art are off the table: not used,
  not ported from, NOT READ**, including as a source of facts extracted by a human or an agent.
  ⚠ "No LICENSE file" is not permission - unlicensed is *stricter* than AGPL, not looser. GPL and
  permissive sources are in bounds with credit in `d1-server/ATTRIBUTION.md` (named files, upstream
  commit). **Our own client outranks all prior art as a specification source.**
  ⇒ `design/licensing.md`
* **One protocol, one implementer.** All wire code for a given protocol lives in one crate, written
  by one session. Two sessions implementing parts of one protocol produce a silent model mismatch.
* **No single format may be described twice.** Wire formats live in Rust (the server must emit them);
  read-only file formats may live in Kaitai. A format that seems to need both is a design error.
* **Never move this tree over exFAT** - it silently mangles filenames containing `?`/`:` and every
  count/hash check still passes.
* **Owned media only.** No redistribution of game, patch or firmware assets. Keep clean-room protocol
  specifications separate from copyrighted content.

---

## Evidence convention

`[C]` confirmed · `[O]` observed, not reproduced · `[R]` reported by another session ·
`[I]` inference · `[U]` unknown, needs an experiment

### Reach tags - *how* a finding was obtained, alongside how confident we are

Confidence alone is not enough once we have our own answering surface, because a finding reached
through our own mock is not evidence about the real service however cleanly it reproduces.

| tag | meaning |
|---|---|
| `observed-live` | from a real service, on the wire |
| `observed-capture` | from a retail-console capture |
| `replayed-capture` | client advanced using recorded real bytes |
| `static-client-inference` | read out of the shipped binary |
| `synthetic-minimal` | our server answered with the least it could |
| `synthetic-generic` | a generic responder answered something plausible |
| `contradicted` | superseded by better evidence |

**Taint propagates.** If a gate was crossed on a synthetic answer, everything downstream is
**`synthetic_ancestor`** even when the downstream request looks authentic. That is provenance, not a
confidence score - and it is what stops us from satisfying our own mocks and calling it a contract.

**Always require confirmation** against a capture, a historical trace, or independent evidence before
promoting a synthetic discovery into the protocol contract - and unconditionally for anything
touching authentication, identity, authoritative state, persistence, economy, or a security boundary.
