# Working in destiny-1-decomp

Decompilation and native PC port of Destiny (PS4, CUSA00219, patch 01.33). Read this before changing anything.

The structure and method come from `lizardpeter/ghosts-decomp` and `lizardpeter/black-ops-1-decomp`. This repo
owns its own copy of the tools and adapts them; there is no shared toolkit. It replaces the earlier research
repo `lizardpeter/destiny-1`, which stays as it is; a path in a note that does not exist here refers to that
repo.

## Mandatory native-only PC architecture

The project owner requires a fully native, properly optimized PC game, not a faster PS4 compatibility layer. The production target is Windows/Linux x86-64, Vulkan and host-native platform services. Original gameplay logic and the faithful decomp are preserved; original console graphics/platform implementations are migration evidence, not the desired production backend.

**NO LEGACY FALLBACK.** New or completed native subsystems must have exactly one production implementation. Do not add environment switches that restore retail Gnm/Gnmx, console command buffers, PS4 graphics pools, old file/platform providers, or other replaced infrastructure. Remove obsolete fallback branches as their replacements become complete. If a required contract remains unreconstructed, identify it explicitly as a blocker, reconstruct it from source evidence, and do not silently claim native completion or hide the failure. Do not turn an unsupported production case into a crash merely to inflate coverage: recover the missing contract before removing its dependency. Original code may be called by an explicitly isolated differential research harness, never as a fallback for a completed native production subsystem. Existing incomplete dependencies are migration debt, not an approved permanent exception.

Priority order:
1. Independent, fence-owned Vulkan resource lifetimes and host-native asset storage; no dependency on recycled console pool addresses.
2. Asynchronous asset ingestion and native texture/mesh preparation before first use; no synchronous detiling/upload in the steady-state draw path.
3. Persistent native material, shader and geometry bindings; direct native render commands from engine state, not repeated console descriptor decoding, re-resolution or synthetic command streams.
4. Efficient multithreaded recording, native batching and GPU-driven work where equivalent; no unnecessary global locks, copies, barriers, queue waits, or per-draw allocations.
5. Ahead-of-time shader translation and pipeline preparation, persistent validated caches; no gameplay compilation in the steady state.
6. Native file I/O, libc, allocation, threads, synchronization, timing and other platform services; remove remaining original PRX and console platform dependencies as complete contracts are recovered.

## Native only: read this before any renderer or platform work

**What went wrong, so it is never repeated.** The owner asked for a native PC game from the start.
For weeks the renderer was instead built as a translator: the engine's setters write PS4 state (register
words, T#/S#/V# descriptors) into its device struct, native code captures that struct into draw
records, and a separate renderer replays them as Vulkan, working out hazards, render targets, feedback
loops and resources afterwards, partly by matching addresses and descriptor words. Then the translator
was optimised step after step (locks, caches, faster lookups, moving a decode from the draw to an
event) and each step was reported as "native" because one PS4 read moved or disappeared. It never was:
the PS4 representation still existed and the translator still ran. Even the gate written on 2026-12-16
let one more such step through (texture bindings keyed by object address, made from the T#). The owner
rejected this work on 2026-11-28 and 2026-12-16. Weeks of work and a large token cost went into it.

**The second mistake (2026-12-18): chipping at the edges.** After the rules below were in force, a
long run of sessions moved inputs of the draw path to the engine boundary one at a time (sampler and
texture ids at the setters, render targets named by fill, CPU-written textures at their writers, slices,
display buffers). Each step was real and checked, but none touched the capture-and-replay core, so after
many sessions the translator had shrunk only about 5% and the owner had to ask why the goal was still so
far. Edge work is not a substitute for replacing the core. From now on:
- The core is replaced first: draws, clears and copies are recorded on Vulkan command buffers at the
  engine's call (docs/native-port-plan.md, "Recording at the call"). Edge work is done only when the
  core step in hand needs it, in the same change.
- (While there was a translator; since 2026-12 its markers are at 0, and this point is history.) Progress is the translator's size. A session that does not shrink it materially (hundreds of lines,
  not single digits) has not made progress, whatever else it did; say so plainly when reporting.
- Probes that compare a new path against the translator are fine, but they do not make the translator
  smaller; do not spend sessions on them.
- When a step will leave the game broken until the next one lands, that is acceptable; a slow,
  always-green route that never reaches the goal is not.

**What native means here, and nothing else counts.** A proper PC engine's device layer *is* its
graphics backend:
- Creating a texture, buffer, shader or sampler makes the Vulkan object at that call and stores its
  native handle in the engine's object. No PS4 descriptor is written, so none can be read.
- Each engine draw context owns a Vulkan command buffer on the engine's own thread. A state setter
  binds or sets Vulkan state on it; a draw call is `vkCmdDraw*` on it, at the call.
- Setting render targets begins rendering. Render targets are Vulkan images placed in Vulkan memory at
  the engine's own offsets. The engine's own flush, wait, decompress and unbind calls are the barriers.
- Command lists are submitted in the engine's own order.
- Game data that only exists in PS4 form (GCN shader binaries, tiled textures) is converted once, ahead
  of time or at load, cached. That is the only conversion allowed.

**Hard rules.**
1. The capture-and-replay renderer is gone: every marker of it in `records/translation_ratchet.tsv` is at 0 and stays there. What is in
   `native/gfx/renderer/` and `native/src/device/` is the native renderer, to be worked on like any other code (its size was limited too
   until 2026-12-29, when the owner lifted that). Do not bring translation code back, and do not extend or optimise any that is found
   elsewhere, except to delete it, unless the owner explicitly asks for that change as a named stopgap.
2. Never write native code that reads the engine's PS4 state: device-struct offsets, register words,
   T#/S#/V# descriptors, PM4, or addresses and descriptor words matched to resources. Never keep a side
   table keyed by engine object addresses: the engine object holds the native handle.
3. Never leave the engine writing a PS4 representation that a native path then converts, whether at the
   draw, at an event or at a setter. Moving a decode earlier is not native work.
4. Never call a step "native" unless, at that engine call, the PS4 representation is gone (written
   nowhere) and the Vulkan object or command is produced there. When reporting, say what still
   translates.
5. When unsure whether work is native, it is not. Pick the next step of the native backend
   (docs/native-port-plan.md, "Native backend") instead.

**Enforced by CI** (`tools/translation_ratchet.py`, workflow `check`): the markers of the translation
layer in `records/translation_ratchet.tsv` (draw records; device-struct reads;
T#/S# decodes; targets matched by words or address; resources looked up by address; PS4 descriptors
written; Gnm helper calls; guest memory watched) may only go down. A commit that lowers one lowers its
baseline in the same commit. A baseline is raised only on the owner's explicit request, and the commit
says so on a line starting `Owner-approved translation exception:`. Every commit that changes code in
`native/`, `enhanced/` or `include/` answers in its message:

```
Native check:
Engine call: <the engine call that now produces the Vulkan object/command itself, or "none (bug fix)">
Gone: <the PS4 representation that no longer exists at that call (not "read less"), or "none">
Ratchet: <the markers that went down, and by how much>
```

A renderer or platform change whose honest answers are "none" is not done and is not progress.

**Replace, never optimise the translation.** Before every change, answer in the commit message: does it
remove a piece of the console-translation layer (capturing the engine's console-format device state into
draw records, decoding descriptors or register words, replaying, guessing hazards, targets or aliasing
from addresses), or does it make that layer faster or smarter? Work that only optimises the translation
layer is not progress toward the goal and is not done, however well it measures, unless the project owner
asks for it explicitly as a named stopgap. The native design works at the engine's own boundaries and
uses what the engine already states: its device-context calls record Vulkan directly on the engine's own
contexts and threads, its explicit synchronisation calls (flush/wait, decompress, unbind before
render-to-texture) become the barriers, its memory pools become Vulkan memory with targets placed at the
engine's own offsets, its own command-list ordering becomes the submission order. When a plan step builds
on the capture/draw-record path, stop and redesign it at the engine boundary first. The current plan and
what each step deletes is in [docs/native-port-plan.md](docs/native-port-plan.md).

Keep original gameplay semantics and the faithful `src/` reconstruction separate from PC enhancements. Native code is not evidence of original binary equivalence by itself. Large coherent patches are preferred over tiny speculative optimizations or repetitive progress reports. Diagnose root causes from original machine code, runtime logs and measured CPU/GPU data. Never sacrifice correctness to make a benchmark look better.

Acceptance: compile and run tests on Windows/Linux, launch the game, compare rendered output and streaming stability (including long runs and pool reuse), measure CPU capture/preparation/recording, GPU time, FPS, frame pacing and memory. Record build SHA, configuration and baseline. A successful compile, native API name, function count or theoretical speedup is NOT proof of PC parity. No fabricated progress or completion percentages. See [native-only architecture](docs/native-only-architecture.md) for the migration checklist.

## The one rule: generated vs authored

Every file is exactly one of these. They never share a folder.

| Kind | Where | Who writes it |
|---|---|---|
| **Generated** | `analysis/<build>/`, `STATUS.md` | Only the scripts in `tools/`. Never hand-edit. |
| **Authored** | `src/`, `include/`, `enhanced/`, `native/`, `backend/`, `tests/`, `docs/`, `records/` | People and agents. |
| **External research** | `analysis/research/` | Research handoffs kept verbatim. Never edit; replace with a newer version. See its README. |
| **Third-party copies** | `third_party/` | Snapshots of other projects, kept verbatim. Never edit; replace with a newer snapshot. See its README. |

If a generated file is wrong, fix the script that wrote it and re-run. Don't patch the output.

## Layout

```
target.toml          builds (sha256 + R2 key of each original file), project id, Ghidra version
STATUS.md            GENERATED progress table
analysis/research/   EXTERNAL research handoffs, verbatim (README lists versions and what's missing)
analysis/bungie-manifest/ GENERATED from Bungie's public D1 content database (tools/manifest; docs/bungie-manifest.md)
analysis/x360-alpha/ GENERATED from the X360 internal alpha's packages (tools/scripts; docs/mission-scripts.md)
third_party/         snapshots of other Destiny 1 projects, verbatim (README: licences, MANIFEST.tsv: commits)
analysis/<build>/    GENERATED per build
  functions.tsv        every function: address, size, unwind length, name, bytes hash, decompile status
  imports.tsv          every imported symbol slot: NID, library, name
  unwind.tsv           function starts and lengths from the unwind table
  pseudocode/<block>.c Ghidra decompiler output, grouped by 64 KB address block
  disasm/<block>.asm   disassembly, same grouping
  ghidra/              Ghidra exports (functions, callgraph, symbols, strings, types.h) + saved project (split tar)
  logs/                pipeline logs
records/             AUTHORED small facts
  names.tsv            identified functions: name, class, subsystem, method, role, evidence
  functions.tsv        status of each reconstructed function
  bugs.tsv             everything worth fixing, for the enhanced build
  import_names.tsv     NID -> library and name, read by the runtime build and the Ghidra pipeline
  translation_ratchet.tsv the console-translation markers and their baselines: counts may only go down (CI)
include/             AUTHORED shared declarations: d1/image.h (image base, globals, calls to the original, the
                     registry of reconstructed functions) and engine structures with named fields
src/                 AUTHORED faithful reconstruction, mirroring the original source tree (see docs/source-tree.md)
enhanced/            AUTHORED overrides of src/ functions for the PC (same layout; each one a row in records/patches.tsv)
native/              AUTHORED d1-native: runs the original executable on a PC (loader, PS4 system layer,
                     native Vulkan renderer). Reconstructed functions from src/ replace original ones here.
backend/             AUTHORED d1-backend: stands in for Bungie's servers
tests/replay/        native replay tests: the original and the src/ reconstruction side by side in one process
                     (docs/verification.md); CI: .github/workflows/replay.yml
docs/<topic>.md      method notes and findings. Topic names, never dates.
tools/               pipeline scripts (ghidra/, model.py, status.py, fetch_originals.py, translation_ratchet.py; archive/: the Bungie.net downloader)
```

Folder and file names describe *what*, never *when*. Dates belong in commit messages.

Originals are never committed. `target.toml` lists each build with its R2 key and sha256, and
`tools/fetch_originals.py` verifies the hash. Helpers for an agent's own access (bucket readers, credentials)
stay out of the repo, and so do one-off probe scripts: a script lives in `tools/` only if the pipeline or CI
runs it.

## How this differs from the other decomp repos

- **No build with symbols exists.** There is no reference to match against. Names come from RTTI, source-path
  and assert strings, log channels, imports and behaviour, and every one is recorded in `records/names.tsv`
  with its evidence. Pseudocode is grouped by address block, not by source file.
- **The port runs the original code.** `native/` loads the PS4 executable and replaces the console's system
  software and GPU with PC code. It is the harness the decompilation is checked in: a reconstructed function
  is swapped in for the original one at its address and the game must behave the same.
- **`native/` is where PC changes live.** The renderer, input, settings and anything else a PC needs are
  there, not in `src/`.

## Faithful and enhanced

**Every function a change touches is decompiled first**, as in `lizardpeter/black-ops-2-decomp`. The faithful
function goes into `src/` with a passing replay test. The PC change is its override in `enhanced/`, with a
`records/patches.tsv` row. Native work never goes straight into hooks with no faithful source behind it. How it's
done: [docs/verification.md](docs/verification.md).

`src/` is the **faithful** decomp: original behaviour, bugs included, verified function by function. Never
fix a bug in `src/`. **Everything worth fixing goes in `records/bugs.tsv`**: columns id (`B` + 4 digits),
build, va, function, source, kind, priority, description, evidence, enhanced (`planned`, `fixed <patch id>`
or `keep`). Kinds: `security`, `crash`, `hang`, `logic`, `ub`, `robustness`, `limit`, `precision`,
`performance`, `quality`.

**Every change to the original game's code is a row in `records/patches.tsv`**: id (`P` + 4 digits),
build, functions, kind (`bugfix`, `security`, `modernize`, `feature`, `quality`), form (hook, replacement,
byte or data patch), description, test, state. Replacing the PS4 itself (system software, GPU, files,
network, window and devices) is platform work in `native/` and is not a patch; changing what Destiny's
own code does is. Changes made so far live as hooks and byte patches in `native/src/hooks.cpp`, with
no faithful source behind them yet. Each one moves to `enhanced/` (an override of a verified `src/`
function, created with the first one) as the decomp reaches it; patches that exist only for offline
play belong with the backend's stand-in for the servers. Research and test switches are listed too,
marked as such.

## Addresses

Image-relative, 8 lowercase hex digits without `0x` (`003527d0`). The executable's first segment has virtual
address 0 and Ghidra loads it at image base 0, so the same number is `FUN_003527d0` in Ghidra and
`eboot.bin+0x3527d0` in the runtime, which maps the image at `0x800000000`. Every tool and table uses the
8-digit form; prose and C++ may write `0x3527D0`.

## Function status ladder

Every function has exactly one status:

`located -> named -> typed -> decompiled -> compiles -> matches -> integrated`

- `located`: entry and size known (analysis)
- `named`: identified. An import's name, or a row in `records/names.tsv` saying what the function is, how
  that was established and on what evidence. These are our names, not Bungie's, unless the evidence says
  the name is in the binary.
- `typed`: prototype known
- `decompiled`: authored source exists in `src/`
- `compiles`: that source builds in CI
- `matches`: passes an automated test against the original
- `integrated`: linked into the runtime in place of the original

`located` and `named` are computed; the rest come only from `records/functions.tsv`. `matches` needs a
passing automated test; CI fails if a record claims more than the tests show, names an address that is not a
function, or points at a source file that does not exist. `STATUS.md` is computed by `tools/status.py`.
Don't track progress anywhere else.

## Rules for every reconstruction

Adapted from black-ops-2-decomp.

1. **Named fields, not raw offsets.** Read a structure through its fields, laid out at the original offsets and
   checked by `static_assert` (e.g. `InputGlobals` in `include/engine/input/input_globals.h`). Pad what isn't
   known; don't invent field names. Extend an existing definition instead of adding a second one.
2. **File what you reproduce.** Anything odd that a faithful reconstruction keeps gets a row in
   `records/bugs.tsv` in the same change, and a comment at the code that points to it.
3. **Say when a name is made up.** There are no symbols for this build: a name in `records/names.tsv` starts its
   note with `name made up` unless a string in the binary gives it.
4. **CI runs every test.** A new test is added to a workflow in the same change. A record can't cite a test that
   CI doesn't run.
5. **`-ffp-contract=off`** for every build of `src/` and `enhanced/`: d1-native, and the replay tests.
6. **A test must be able to fail.** For a new harness or unit, check that a deliberate change fails it.

## Working rules

- Root-cause fixes only; no workarounds that hide a symptom.
- Verify with the game running and rendered frames, and say what was not tested. Report measured numbers.
- Keep `docs/` and the READMEs current with the code in the same change.
- The graph database (`uregraph`) is derived from `records/` and `analysis/`; no code text in the graph.
