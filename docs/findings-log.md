# Reverse-Engineering Log

## 2026-09-03 — Sample acquisition and first verified parse

### Input

Google Drive supplied binary: `ps4_arch_cabal_005b_1.pkg`

- materialized local filename: `ps4_arch_cabal_005b_1.pkg.bin`
- size: `89,044,992` bytes
- SHA-256: `d44f2dcbaef32743da9657e38691bcd91372fd9550e96ea3d99a9ce9440c24e0`

### Container/header findings

- D1 Tiger package version = `24`
- platform code = `7` = PS4
- package id = `91` = `0x005B`
- patch id = `1`
- version fields = `3.0`
- language = none
- tool string = `evil tool_lib test pc_x64 46419.15.08.16.1336.evil 15.08.16 1336`
- header-declared file size exactly matches actual file size

### Tables

- file entries = `667`, at `0x1000`
- blocks = `626`, at `0x4000`
- named tags = `0`
- file-entry table SHA-1 from bytes: `8baf1f6f7e20e85c1475d097780264a1307a316b` — matches header
- block table SHA-1 from bytes: `aa689bff4f38d0b9c32ca34d93de3b1a73ea79bc` — matches header
- named-tag header hash is all zero because count is zero; do not incorrectly compare to SHA1(empty)

### Entry type/subtype census

| Type | Subtype | Count |
|---:|---:|---:|
| 1 | 7 | 163 |
| 16 | 0 | 146 |
| 32 | 7 | 122 |
| 5 | 1 | 122 |
| 32 | 1 | 30 |
| 65 | 1 | 30 |
| 1 | 4 | 11 |
| 32 | 4 | 11 |
| 1 | 6 | 9 |
| 32 | 6 | 9 |
| 1 | 8 | 7 |
| 32 | 8 | 7 |

Observation: several exact-count pairings strongly suggest descriptor/payload or related resource classes. This is only a **HYPOTHESIS** until entry contents are decompressed and references followed.

### References

- `0xFFFFFFFF`: 312 entries
- `0x80801AD7`: 136 entries
- `0x80800861`: 8 entries
- many references point to hashes inside package `0x005B` itself, beginning around `0x808B603A`

### Blocks

- all 626 blocks use patch id `1`
- all 626 blocks have flags `0x1`
- therefore all are compressed and none are encrypted under known flag interpretation
- no entry starts outside the block table
- no entry's calculated block span overruns the block table

### Immediate next step

Obtain an Oodle-compatible decompressor in the analysis environment, decompress all logical blocks, reconstruct every entry losslessly, then perform:

1. per-entry SHA256 and byte signatures
2. reference graph
3. 0x8080 tag structure identification
4. resource type clustering
5. mesh/texture/static-map candidate discovery
6. source-schema correlation with Charm/Phonon/tiger-pkg

## 2026-09-03 — Dependency graph and resource-class identification

Generated a package-local dependency graph from all 667 file entries.

### Reference partition

- sentinel `FFFFFFFF`: 312
- same-package FileHash references: 209
- external FileHash references: 146
- non-FileHash references: 0

All 146 external references originate from `type=16, subtype=0` entries and resolve into package-ID 0 namespace. Frequencies:

- `80801AD7`: 136
- `80800861`: 8
- `80801AF2`: 1
- `80801BD9`: 1

This strongly separates structured-tag class/shared references from local GPU/resource payload links.

### Exact local transitions

- `122 × (32,7) -> (1,7)`
- `30 × (32,1) -> (65,1)`
- `30 × (65,1) -> (5,1)`
- `11 × (32,4) -> (1,4)`
- `9 × (32,6) -> (1,6)`
- `7 × (32,8) -> (1,8)`

These relationships are saved as JSON, CSV and DOT under `evidence/graphs/ps4_arch_cabal_005b_1/`.

### D1 resource names correlated with current QuickTag

Current QuickTag's version-specific D1 classifier identifies:
- `16:0` Tag
- `32:1` Texture2D header
- `32:4 / 1:4` VertexBuffer header/data
- `32:6 / 1:6` IndexBuffer header/data
- `32:8 / 1:8` PixelShader header/data

It leaves subtype 7 unresolved/commented as ConstantBuffer for D1. We preserve that uncertainty.

### Geometry header cross-validation with Charm

- Charm `SVertexHeader` is 12 bytes; all 11 sample `32:4` entries are 12 bytes.
- Charm `SIndexHeader` is 24 bytes; all 9 sample `32:6` entries are 24 bytes.

These sample/source agreements upgrade the geometry header roles to `CONFIRMED_CROSS_SOURCE`.

### Texture reference-chain cross-validation

All 30 `32:1` Texture2D headers point to `65:1`; each of those 30 entries points to `5:1`.

Charm's D1 texture path explicitly follows a texture header reference and, when that referenced file has another valid reference, uses the second reference as the texture data source. This independently corroborates the semantic role of our exact two-hop chain.

Project-local names:
- `65:1` = `D1TextureIntermediate`
- `5:1` = `D1TextureTerminalPayload`

These are **role labels only**, not claimed official Tiger type names.

## 2026-09-03 — FileEntry `entry_b` middle-byte census

Across all 667 entries:

- bits 8..15 are always zero.
- bits 16..23 are nonzero and take exactly seven values:
  - 10: 257
  - 14: 37
  - 15: 173
  - 20: 4
  - 21: 190
  - 24: 4
  - 26: 2

The byte clearly carries structured metadata but its semantics are not yet identified. Full statistics, including type/subtype correlation, are stored in `evidence/analysis/ps4_arch_cabal_005b_1/entry_b_stats.json`.

## 2026-09-03 — Oodle decompression investigation

All sample blocks require decompression before payload-level validation. Independent current D1 implementations use Oodle 3 (`OodleLZ_Decompress`) for ROI packages.

The real sample's first compressed block begins `B7 43 E2 90 ...`, and later blocks also begin with `B7`. This is not sufficient evidence to identify the codec and is not treated as a standard modern Kraken stream.

Open-source Kraken-family implementations were reviewed as possible research aids, but have **not** been demonstrated compatible with these D1 block streams. The preferred immediate path is a user-owned `oo2core_3_win64.dll` loaded at runtime via a Linux-compatible wrapper. The proprietary runtime will not be committed into this research workspace.

## 2026-09-03 — Stored block SHA-1 semantics binary-confirmed

A dedicated verifier hashed the exact stored payload bytes for every block record in `ps4_arch_cabal_005b_1.pkg`.

- block records checked: **626**
- exact SHA-1 matches: **626 / 626**
- mismatches: **0**

Therefore, for this real PS4 Tiger v24 sample, `D1BlockEntry.sha1[20]` is **CONFIRMED_BINARY** as the SHA-1 of the block's stored on-disk payload (`offset .. offset+size`) before decompression.

Regression artifact: `evidence/packages/ps4_arch_cabal_005b_1.block_sha1_verification.json`.

## 2026-09-03 — FileEntry middle metadata byte is a reference-chain invariant

The unknown byte `entry_b[23:16]` was compared across all 209 same-package reference edges. It is preserved across **209 / 209** local links, with zero mismatches. This includes every known GPU header/data pair and every texture two-hop chain.

Examples:

- `32:7(mid=21) -> 1:7(mid=21)` — 61
- `32:7(mid=10) -> 1:7(mid=10)` — 59
- `32:1(mid=15) -> 65:1(mid=15) -> 5:1(mid=15)` — 19 chains
- `32:1(mid=14) -> 65:1(mid=14) -> 5:1(mid=14)` — 9 chains
- `32:4(mid=15) -> 1:4(mid=15)` — 11
- `32:6(mid=15) -> 1:6(mid=15)` — 8

This makes the byte very unlikely to be arbitrary per-entry data. It behaves like resource-family / allocation / streaming metadata propagated along linked resources. Its exact meaning remains **UNKNOWN**.

## 2026-09-03 — Header signature-area observation

The header field currently named `header_signature_offset` contains `0x800`. At exactly `0x800`, the package contains a dense 256-byte blob, followed by zero padding.

- offset: `0x800`
- observed blob length: `0x100` / 256 bytes
- non-zero bytes: 255 / 256
- SHA-256: `14ab10e5ee661c17cf2166916cd143c7bc988c115e23b8aae2a86d4e92d6ee6e`

The location and size are **CONFIRMED_BINARY**. Calling it a cryptographic/RSA signature remains **SOURCE_DERIVED/HYPOTHESIS** until its verification scheme/key is identified.

## 2026-09-03 — ROI structured-tag class resolution

The external/shared `reference` values on `16:0` entries were compared against QuickTag's version-specific `CLASSES_DESTINY_ROI` registry rather than a D2 or TTK registry.

Resolved in the canonical Cabal sample:

- `0x80801AD7` = `s_technique` — **136 entries**
- `0x80801BD9` = `s_expensive_light` — **1 entry**

Unresolved for ROI:

- `0x80800861` — 8 entries. QuickTag names this `s_pattern_component` in its **TTK** class table, but the ROI table uses `0x80800715` for `s_pattern_component`; therefore the TTK name is **not promoted** for our ROI sample.
- `0x80801AF2` — 1 entry, no ROI mapping found in the current QuickTag class registry.

This establishes that at least 136/146 structured tags in `arch_cabal` are shader/material **technique** tags and one is an expensive-light tag.

## 2026-09-03 — Dedicated ROI PS4 Texture2D header identified

QuickTag's current `TextureHeaderRoiPs4` parser resolves the canonical sample's `32:1` stored-size question: the struct ends at offset `0x3C`, exactly matching all 30 real Texture2D-header entry lengths. Source-derived layout: data size at `0x00`, two unknown bytes, packed GCN format at `0x06`, skipped/unknown region through `0x23`, `0xBEEFCAFE` at `0x24`, width/height/depth/array-size at `0x28..0x2F`, and three flag words at `0x30..0x3B`.

QuickTag also has a distinct ROI Xbox One header beginning with DXGI format + `tile_mode`, with `0xBEEFCAFE` at `0x2C`. This is recorded as a planned PS4↔Xbox differential validation target.

## 2026-09-03 — GitHub repository becomes canonical durable workspace

The private repository `lizardpeter/destiny-1` is now the durable source of truth. Runtime copies under `/mnt/data/Destiny1_Reversal/` are working mirrors for binary analysis and generated assets. The repository was initialized with safety ignores that exclude raw game package bytes, proprietary Oodle DLLs, compiled runtime bridges, caches, and bulk generated exports.

During migration, stale documentation was corrected before commit: the Xbox corpus is no longer marked pending mount, Oodle decompression is no longer treated as a blocker, the Xbox texture tail is retired as an unknown, and subtype 7 is promoted from loose hypothesis to `STRONGLY_SUPPORTED` ConstantBuffer role while retaining the neutral project name `GpuSubtype7`.


## 2026-09-26 — PS4 executable/code-graph track established

Executable reversal was explicitly separated from the Rust game repository and
made part of this canonical Destiny reversal workspace.

Public build evidence currently closes:

- CUSA00219 01.29 decrypted eboot SHA-256 is publicly reported as
  `7271fcb926401df8defb126cb8eb2b247134138b81e401bbacb2ab60791b795`.
- CUSA00219 01.33 is represented by an owner-dumped, unmodified shadPS4
  compatibility report.
- Multiple 01.33 emulator mappings crash in the Graphics Heartbeat thread at
  different absolute addresses but normalize to `eboot+0xFAAF4`.
- A verified 01.29 dump independently reports the same relative offset from a
  different load base. This is retained as a relocation-stable runtime anchor,
  not a proven function identity.

New code-side tooling now covers:

1. exact executable fingerprinting and SELF/ELF structural intake;
2. embedded ELF64/program-segment recovery;
3. offset-stable printable-string extraction;
4. Ghidra export of functions, exact body ranges, calls, imports, strings/xrefs;
5. per-function exact instruction-byte and mnemonic-sequence fingerprints;
6. graph-native deterministic node/edge normalization;
7. conservative promotion into the durable knowledge schema;
8. cross-version function matching with explicit proof tiers.

No retail executable bytes are committed. The immediate next evidence target is
any already-decrypted D1 PS4 executable from a known build; 01.29 is sufficient
to begin code-side function recovery while 01.33 remains the canonical final
target.


## 2026-10-12 — Global channel source of TFX opcode 0x4B closed; channel names recovered

Executable side (CUSA00219 01.33, angr decompiles under
`reconstruction/.../engine/graphics/decompiled/`):

- `frame_setup` 0x80AA80 points render-context `ctx+0x13F0` (the table RoI TFX
  opcode 0x4B indexes) at `renderer+0x18958`.
- `global_channels_copy_to_renderer` 0x8162D0, called each frame from
  `renderer_frame_prepare` 0x7ECBC0, fills that array from the global channel
  store `g_26f1fc0` (vec4 x count `g_26f1fc8`, 0x1000-byte heap
  "Extracted global channel data", allocated by 0x815420).
- Defaults come from the GlobalChannelDefaults tag (`g_26f1ff0`, loaded by
  0x8154E0): +0x08 hash array, +0x18 vec4 defaults — the same layout already
  closed by `tools/d1_global_channel_defaults_decode.py` for tag `80AE4005`.
- Accessors: `global_channel_get` 0x816100, `global_channel_set` 0x816170
  (honours override bits `g_26f1fcc`), `global_channel_find` 0x816240 (hash ->
  index, linear search of the tag's hash array).
- Runtime writers found so far: `c_sun_manager` (RTTI typeinfo 0x1949590,
  vtable 0x1949560, base `c_game_system_interface`). Slot 2 (0x8B1F10) resolves
  eight channel indices by hash; non-virtual updates 0x8B2020 (directions),
  0x8B23F0 (intensity fade by kind-2 volumes) and 0x8B2850 (shadow mode) run
  every frame from `lighting_frame_update` 0x7EBFC0.

Hash function: `0x5C579DFA` (a c_sun_manager key) is FNV-1 32 of
`sun_light_direction`, a string present verbatim in the binary. Dictionary
preimages then name 52 of the 100 channels in tag `80AE4005`
(`evidence/generated/d1_global_channel_names.json`,
`tools/d1_global_channel_names.py`). For the 0x4B frontier:

| index | hash | name | status |
|---|---|---|---|
| 0x11 | 90745795 | sun_color | STRONGLY_SUPPORTED |
| 0x28 | 1191B30B | — | UNKNOWN |
| 0x30 | E9EE5E9C | sun_transmission_color | STRONGLY_SUPPORTED |
| 0x60 | 0AD675E2 | lighting_cinematic_override | STRONGLY_SUPPORTED |

Not yet closed: who writes `sun_color`, `sun_transmission_color` and
`lighting_cinematic_override` at runtime (candidates: the per-frame passes
0x815600 / 0x815790, which blend from tag/volume data). Index 0x28 stays
unnamed.


## 2026-10-12 — Recompilation boundary: firmware import surface vs. shadPS4

`tools/eboot/d1_import_surface.py` -> `records/import_names.tsv`
(shadPS4 checkout `e0a46675`, 2026-10-11).

Game-shipped code to recompile: `eboot.bin` plus two decrypted modules from
`sce_module/` — `libc.prx` (exports `libc`) and `libSceFios2.prx` (exports
`libSceFios2`). 165 eboot imports and 8 libc imports resolve to these and need
no reimplementation.

Firmware surface (unique library+NID across all three): **557 imports, 19,710
direct call sites**.

| status vs shadPS4 | imports | call sites |
|---|---|---|
| implemented | 444 | 19,376 |
| trivial body (stub or one-line accessor; heuristic) | 72 | 196 |
| not registered | 41 | 138 |

- libkernel dominates: 221 imports, ~18,500 call sites (mostly pthread mutex /
  cond). All but 7 are registered in shadPS4.
- Not registered: PSN social extras (Facebook SNS + dialog, in-game messaging,
  GameCustomDataDialog, coredump) and 13 `libSceLibcInternal` C functions used
  by `libSceFios2.prx` (printf, vsnprintf, time functions) — the latter map
  directly onto host libc.
- Graphics: only 15 `libSceGnmDriver` imports (shader-stage setters,
  default-state init, submit/flip). Command buffers are built by Gnm code
  statically linked into the eboot, so a recompilation needs a PM4 + GCN
  shader translator (shadPS4's `video_core` is the reference), not more HLE.
- `call_sites` counts direct calls into PLT stubs only; submit/flip are called
  through pointers and show 0. The eboot total (31,219) matches the
  independent capstone call index exactly.


## 2026-10-12 — GPU side of a recompilation: PM4 packets and GCN shaders vs. shadPS4

shadPS4 checkout `e0a46675` (2026-10-11).

### PM4 command packets (`tools/eboot/d1_pm4_emitters.py` -> `evidence/generated/d1_pm4_emitters.json`)

The statically linked Gnm builders sit in `0xF7C000–0xF88000` (draw/dispatch
command buffer) and `0x1005800–0x1005B00` (constant-engine buffer), and are
called from Bungie's renderer around `0x7DF000–0x7E3000`. They write
**25 distinct type-3 opcodes**; every one has a handler in shadPS4's Liverpool
command processor.

- `SET_PREDICATION` is only logged as unimplemented by shadPS4, but its two
  builders (`0xF809F0`, `0xF80A80`) have no direct callers.
- No indirect draws/dispatches, no `INDIRECT_BUFFER` (submission goes through
  `sceGnmSubmitCommandBuffers`), no async compute queue: dispatches go on the
  graphics ring (`DISPATCH_DIRECT` with the compute shader-type bit).
- Sub-modes checked by hand: `WRITE_DATA` always uses dst_sel 2 (memory) with
  `wr_one_addr = 0`, both supported. `DMA_DATA` uses caller-chosen src_sel with
  dst_sel memory or GDS; shadPS4 handles every pair except GDS→GDS. The
  fence helper at `0xF80AE0` fills memory from immediate data (src_sel DATA).
- Explicit `EVENT_WRITE` types seen at call sites: 0x2C, 0x2E, 0x31 (cache
  flush/partial-flush events; logged and ignored by shadPS4). Draw builders
  append EVENT_WRITE 0x35.

### GCN shaders (`tools/eboot/d1_gcn_isa_census.py` -> `evidence/generated/d1_gcn_isa_census.json`)

Corpus: every native shader payload (FileEntry type 1, subtypes 8, 9, 11, 12,
all ending in an `OrbShdr` footer) in the 49 package families the repository
already references — 14,849 entries, **13,692 unique shaders**, 2,525,868
instructions. Stages: 9,046 pixel, 4,545 vertex, 49 hull, 34 local, 18 domain.
Blocks were decoded with the project's Oodle 3 pipeline (exact raw-length rule)
using a scratch-only DLL; no DLL or shader bytes were committed.

- Decoding is exact for all 13,692 shaders: each consumes its OrbShdr code
  length and ends in `S_ENDPGM`. The decoder agrees instruction-for-instruction
  (170/170) with the two independent gfx700 disassemblies already in
  `evidence/generated/`.
- **129 distinct opcodes; all 129 are translated by shadPS4** (names and
  aliases taken from its own opcode tables, e.g. `V_CMP_LG_I32` = `V_CMP_NE_I32`).
- Heaviest use: V_MUL_F32, V_MAC_F32, V_MOV_B32, S_WAITCNT, V_INTERP_P1/P2,
  IMAGE_SAMPLE. Less common but present: DS_SWIZZLE_B32 (453 shaders),
  V_READLANE/V_WRITELANE (241), cube-map ops (1,260), tessellation stages.
- Not covered by this census: operand-level limits (export/render-target
  formats, image formats, MIMG modifiers) and the fetch shaders Gnm generates at
  run time; the 49 families are a sample of the game, not every package.


## 2026-10-12 — CPU side of a recompilation: x86-64 portability census

`tools/eboot/d1_x86_portability_census.py` -> `evidence/generated/d1_x86_portability.json`.

The PS4 CPU (AMD Jaguar) is x86-64, so the game's machine code can run
natively on a PC; a recompilation is relinking plus patching the places where
console and host differ. Function ranges come from each module's
`.eh_frame_hdr` FDE table (exact starts and lengths), minus the clang jump
tables that the PS4 toolchain places inside `.text`.

- **Functions:** eboot 54,533 (18.4 MB of code), libc.prx 1,999,
  libSceFios2.prx 649 — 57,181 in total. (The earlier prologue-scan estimate
  of ~38k missed frame-pointer-less leaf functions.)
- **AMD-only instructions:** no SSE4a (EXTRQ / INSERTQ / MOVNTSS / MOVNTSD)
  anywhere, so nothing faults on Intel hosts.
- **Precision differences:** 1,789 VRSQRTPS and 315 VRCPPS (all eboot). They run
  everywhere but give different low bits on Intel than on the PS4; shadPS4
  rewrites exactly these two to AMD-accurate sequences on Intel hosts.
- **TLS:** 2,542 `mov r64, fs:[0]` thread-control-block loads in the eboot; no
  other FS-relative operands. A recompile must redirect these (shadPS4 patches
  the same idiom).
- **No direct system calls** in game code (the earlier linear-sweep hits were in
  `.rodata`): every OS interaction goes through the imported firmware functions.
- **Timing / CPU identification:** 1,199 RDTSC + 1 RDTSCP (must agree with
  whatever `sceKernelGetTscFrequency` reports), 4 CPUID in one detection routine
  at `0xF12082`. 169 `int 0x41` and 180 `int3` sit on assert/debug-break paths.
- **Host CPU baseline:** ~565k VEX-encoded (AVX-128) instructions, BMI1
  (BEXTR register form ×2,492, ANDN, BLSI, BLSR, TZCNT), MOVBE ×255, LZCNT, POPCNT.
  No F16C, AES, CLMUL, and none of the instructions Jaguar lacks (AVX2, FMA3,
  FMA4, XOP, TBM) — that zero also shows the sweep stayed in real code. In host
  terms the code needs an Intel Haswell / AMD Zen class CPU or newer.
- **Indirect control flow:** 16,625 indirect calls and 2,677 indirect jumps.
  Irrelevant for an x86-64→x86-64 relink; they are the hard part only if the
  code were lifted to C or another architecture.


## 2026-10-12 — Native prototype boots Destiny 1 to the title screen (`native/`)

`native/` is a new Linux x86-64 program (`d1-native`) that runs the original
01.33 eboot and the two game-shipped modules as native code: an ELF-SCE loader
and linker, host implementations of the firmware functions it needs, and a null
GPU. Details in `native/README.md`.

What happens on a run (60–90 s, headless, no network):

1. Linking: 3,292 imports resolve to the game modules, 262+ to host code, the rest
   to logging stubs that return 0. 2,542 `fs:[0]` TCB loads are retargeted to GS.
2. `libSceFios2.prx` and `libc.prx` module_start succeed; the eboot entry runs.
3. Start-up creates the engine's threads (job ×4, async_job ×4, Graphics
   Heartbeat, Wwise `AK::EventManager`/`AK::IOThread`, voice, file I/O, NP),
   initialises audio, video out and Gnm, reads `sku_config.txt`, opens
   `ps4_client_bootstrap_unp4_0`, `ps4_ui_startup_unp4_0` and
   `ps4_ui_bootflow_unp4_0`, and hides the boot splash.
4. The frame loop runs at ~31 flips/s; each frame submits ~54 auto-index draws
   (≈1.4 k PM4 packets) — the title screen.
5. With Cross pressed the bootflow advances and stops at the online gate.

Two crashes were fixed on the way:

- `eboot+0x5D479`: an allocation-tracking call-stack capture walks eight saved-rbp
  frames; guest calls now start from a self-referencing terminal frame.
- `eboot+0xFAAF4` in **Graphics Heartbeat** — the same offset reported by shadPS4
  users (2026-09-26 entry). The heartbeat waits for a GPU frame counter; while
  waiting it tries to steal a job (`0xFB860` → `0xFAAC0`), which dereferences a
  per-thread job-system context (TLS offset −0x1068 + 0x58, set only on job
  threads by `0xFAD30`). It is only reached when GPU end-of-pipe interrupts never
  arrive; with EOP fences and interrupts delivered the wait completes and the
  path is not taken.

### Engine logging recovered

Release builds keep every log call but have no threshold table, so all messages
are dropped. `0xE4D70(channel, level)` is the gate (threshold defaults to 5) and
`0xE4AA0(message_id, text)` the emitter; hooking both (`D1_GAME_LOG=1`) prints
the engine's own log. The `world_controller:state_manager` states are named by
the table at `0x1945340` (bootflow:media_check … bootflow:prepare_for_orbit,
character:signin, character:prologue, …).

Observed bootflow with no network:

```
bootflow:media_check -> bootload -> intro_screen_display -> start   (title, waits for Cross)
start -> platform_signin
  demonware: sceNetCtlGetInfo failed (80412104); create socket failed
  Prerequisite ENUM(6) failed for reason 'error.no_ethernet_link'
platform_signin -> cleanup (kick_to_bootflow_start) -> start          (loop)
```

DemonWare 48 (`D:\bungie\external_libraries\DemonWare\48\...`) is the transport
library; `sku_manager` reports sku_type 2 `north_america_digital`, base content
version `56578-1-3407992`.

### Second gate: Bungie STUN during platform_signin

With `D1_NET=link` (interface up, real host UDP sockets, local PSN user
reported signed in, DNS refused) the ethernet prerequisite passes and
`bootflow:platform_signin` instead runs DemonWare's NAT discovery. It resolves
`stun1`–`stun8` under `signon.deadorbit.net` and `signon.gravityshavings.net`
(Bungie domains), cannot, logs `External STUN client failed`, and leaves with
`error.transport_method_invalid` → cleanup → `bootflow:start`. Every later
bootflow state (account_signin, bap_signin, investment_signin, profile_setup,
prepare_for_orbit) is reached only after this one, so reaching orbit needs
either a local stand-in for Bungie's sign-on / DemonWare / BAP services or a
client-side bypass of those states.

### Bypass investigation: world_controller state machine and the first three gates

`world_controller:state_manager` states (name table `0x1945340`, 37 entries):
bootflow:media_check, bootload, intro_screen_display, start, platform_signin,
platform_account_warnings, enumerate_content_rights, account_signin, eula, upsell,
email, confirm_account_transfer, content_check, content_install,
insufficient_content_space, illegal_dlc_media, queuing, package_registration,
bap_signin, investment_signin, profile_setup, prepare_for_orbit;
character:signin, character:prologue; cleanup; setup:orbit_loading, orbit,
activity_session_creation, matchmaking, activity_host_setup,
prologue_intro_loading, orbit_outro, activity_world_transition;
activity:initial_slice_set_loading, physics_join, in_world, watch_video.

- State-change reasons: 284-entry table built at start-up (`0x785650`), base
  `0x26CAF40`, stride 16 (`0x783960` maps index → name). `error.no_ethernet_link`
  = 143, `error.transport_method_invalid` = 144.
- Prerequisites: each state has a 38-bit prerequisite mask (`state+8`);
  `0x792CD0` walks it and calls `0x792ED0(state, n, ctx, &reason)` → 0 satisfied,
  1 pending, 2 failed (failure → `0x783EE0(cleanup, reason)`). ENUM(6) is the
  ethernet-link prerequisite (`0x7927B0`).
- platform_signin's own update (`0x79F310`) requires the DemonWare network start
  object (`g_2F66F68`, status 2 = started; `0x2EB340` / `0x2EBD40`) and the
  platform user's online flags; otherwise it requests cleanup with
  `transport_method_invalid` via `0x784E50`.

With `D1_BYPASS=prereq,transport` and `D1_NET=link`:

```
platform_signin -> platform_account_warnings -> enumerate_content_rights -> account_signin
  networking:signon: _retrieving_platform_token
  POST https://auth.api.sp-int.ac.playstation.net:443/2.0/oauth/token   (not sent)
  retrieveSCEAccessToken returned result code 715 -> signon _error
account_signin -> cleanup (error.bungie_server_connection) -> start
```

account_signin is the Bungie sign-on service (`c_signon_service_client`): it needs a
PSN OAuth token, then a sign-on request to Bungie. The states after it
(bap_signin, investment_signin, profile_setup) load the account, characters and
inventory from Bungie's BAP / investment services, and activities run against a
remote activity host (`c_investment_bap_message_client_to_bap_get_activity_host_proxy_request`,
`..._activity_host_to_world_server_response`). The client does contain offline /
host-migration session code (`Creating offline host migration session`), so
whether it can host a world locally is the next question to answer.

## 2026-10-12 — First rendered frames: temporary renderer in d1-native

`native/renderer/` builds shadPS4's `video_core` and `shader_recompiler` (from an
external checkout, tested at `e0a46675`) into d1-native with
`-DD1_RENDERER_SHADPS4=ON -DSHADPS4_DIR=...`. It is a stop-gap until the planned
Rust/Vulkan renderer; it makes the combined binary GPL-2.0-or-later, and none of
shadPS4's source is copied into this repository apart from the Gnm command
builders and flip patching in `renderer/glue/d1_renderer.cpp`.

What d1-native supplies in place of shadPS4's emulator core
(`renderer/glue/core_glue.cpp`, `renderer/shim/`):

- Guest memory: the guest runs natively, so guest addresses are host addresses.
  Direct/flexible mappings are reported to the rasterizer (`MapMemory` +
  `RegisterMemory`); GPU writes back to guest memory go through `/proc/self/mem`
  so they do not trip write tracking.
- CPU write tracking: the rasterizer write-protects pages it caches; d1-native's
  SIGSEGV handler hands such faults to it first. Kernel reads into protected pages
  would fail with EFAULT, so `sceKernelRead`/`Pread` touch the destination first.
- Flips: the game's last DCB of a frame ends in a 64-dword `prepareFlip` NOP
  (`0xC03E1000`), which is patched into a label write plus a flip marker; the
  command processor raises GfxFlip in stream order, d1-native updates flip status
  and events, and optionally saves the frame (`D1_FRAMES=<dir>`,
  `D1_FRAME_EVERY=<n>`).
- Headless Vulkan: a window-system-"Headless" instance, no swapchain. Tested on
  lavapipe (llvmpipe, Vulkan 1.4) in the container.

One game-side fix was needed: `eboot+0xFAAF4` again, now in the Graphics
Heartbeat's wait for the GPU frame counter (`0x7DD1CA`). While waiting, the
heartbeat calls `0xFB860` → `0xFAAC0` to run a pending job, which dereferences the
thread's job context (TLS slot read by `0xFC520`, set only for job-system threads
by `0xFAD30`, whose only writer is `0xFC540`). The heartbeat is not a job thread,
so the path crashes whenever the GPU is behind. A guard hook on `0xFAAC0` returns
"no job run" when the context is null; the caller then sleeps 300 µs and polls
again. This is very likely the same crash shadPS4 users report for 01.29/01.33.

Result on lavapipe (software rendering, ~13 frames/s): the Bungie logo, the
animated DESTINY title, and — without network — the "ATTENTION / No internet
connection detected … canary" dialog (`error.no_ethernet_link`), all rendered
correctly at 1920×1080 by the game's own shaders.

### Window and input

The renderer build now opens an SDL2 window (X11/Wayland) and presents each
flipped video-out buffer through a Vulkan swapchain, letterboxed. Keyboard and
SDL game controllers feed `scePadRead`/`scePadReadState`. Checked under Xvfb with
injected key presses: title screen ("PRESS ⊗ TO PLAY") → Enter → platform_signin →
no-network dialog → Enter → back to the title.

### Backend routing (`D1_BACKEND`)

Decision: the online services are to be replaced by a backend server of our own,
run on the same machine for testing and on another machine later, never the real
services. d1-native now takes the server's address from `D1_BACKEND`:

- DNS: names under `deadorbit.net`, `gravityshavings.net`, `bungie.net`,
  `bungie.com`, `demonware.net`, `playstation.net` and
  `sonyentertainmentnetwork.com` resolve to the backend; everything else is
  refused. The eboot's own host list: `signon.{deadorbit,gravityshavings}.net`,
  `stun1-8.signon.{deadorbit,gravityshavings}.net`, `stun.{us,eu,jp,au}.demonware.net`,
  `dm-partnernet.upload.deadorbit.net`, `www.bungie.net`, `help.bungie.net`,
  `auth.api.%s.ac.playstation.net/2.0/oauth/token`.
- HTTP(S) through libSceHttp is sent as plain HTTP/1.1 to the backend
  (`D1_BACKEND_HTTP_PORT`, default 8080) with the original `Host` header and an
  `X-D1-Original-URL` header; the response is returned to the game as is.
  Since libSceHttp is HLE, TLS never comes into it.

First request received by a probe server (with `D1_BYPASS=prereq,transport`):
`POST https://auth.api.sp-int.ac.playstation.net/2.0/oauth/token`, form-encoded
`grant_type=authorization_code`, the game's PSN client id/secret, the
authorization code from `sceNpAuthGetAuthorizationCode`, scope
`openid,openid:duid,psn:s2s`. With an error answer the game retries every ~9 s.
This is the first thing the backend must answer (an OAuth token response).

### Activity host: what the client contains (first pass)

- World-controller modes (`0x751EE0` → `0x78F660`, names at `0x19458E0`):
  `SWC`, `DWC`, `EWC` (`c_editor_world_controller`), `OWC`
  (`c_online_world_controller`), `AHWC` (activity host). The retail client builds
  only the EWC and OWC objects (`0x78F570`: slots 2 and 3); AHWC has a name and a
  slot but **no implementation in the client** — the activity host's own logic
  ships only on Bungie's servers. The status line "ACTIVITY HOST RUNNING OUT OF
  PROCESS (AHWC)" (`0xAE681D`) is debug text for that mode.
- Mode choice at start-up (`0x52C020`): a stripped override (`0x1CF60` → −1), then
  EWC if the start-up flag read by `0x239B70` is set, otherwise OWC. Forcing EWC
  (`D1_WORLD_CONTROLLER=editor`) runs the main loop but never starts the bootflow
  or video; the editor controller presumably waits for tool commands. Not a
  shortcut to offline play.
- The command line parser (`0x1730`) still accepts `/init:<file>.txt`, `/user:`
  and `/machine_name:`, but `console_execute_commands_from_buffer not supported in
  release` (`0x6E95F0`) — init files cannot run console commands in this build.
- What the client simulates itself: AI actors, path finding, perception, the
  AI spawn system, squads and encounters (`ai: actor executor update job`,
  `c_ai_spawn_system`, `encounter manager`), player spawning, physics, entity
  authority hand-off between peers (`simulation_queue_entity_claim_authority`,
  `authority-over-domain`). It loads activities by name from registered maps
  (`0x7A3B70`: "could not find a registered Orbit or bootstrap map").
- What goes through the activity host: the 50+ `client_to_activity_host_*`,
  `activity_host_to_client_*`, `bap_to_activity_host_*` and `*_world_server_*`
  message types — session/reservation management, activity start-up
  ("activity host startup request/response"), authoritative counts
  ("critical squad … alive count client vs auth"), and the world server's item,
  kill, progression and talent-grid records.

Working conclusion: the combat simulation is client-side, so a local backend does
not need to run the game world. It needs to (1) answer the services (sign-on, BAP,
investment) and (2) implement the activity host's *protocol role* — session
start-up, reservations, authoritative bookkeeping and rewards — which is message
handling rather than world simulation. How much game logic hides inside (2)
(mission progression, objective state) is the next thing to measure, by decoding
the activity host message payloads.

### Frame rate unlock

The 30 fps cap is the game's own limiter, not the flip rate or vblank (raising the
emulated vblank to 120 Hz changed nothing). `0x593F00` builds the "time control
config globals" (pointer `0x26BCD08`, 0x48 bytes) from a config of float seconds:
`+0x08` frame period µs (33366 = 29.97 fps), `+0x10` 15000, `+0x18`…`+0x30`
vblank-derived periods (16683 µs = 59.94 Hz), `+0x38` integer target fps (30).
The main loop (`0x594460`) waits for the next period; `0x593890` (frame time in
seconds) and `0x5938B0` (fps) derive from `+0x08` and feed `0x591710`.

`D1_FPS=<n>` (hook on `0x593F00`) rewrites `+0x08` and `+0x38`. Measured with the
null GPU: 60 → 64 flips/s, 120 → 127, 240 → 251 (30 s runs including start-up).
The intro screen lasts 6.9 s at both 30 and 60 fps, so UI timing is wall-clock
based. Whether in-world simulation (movement, physics, animation) stays correct
needs testing in a world.

Low latency (renderer build): Mailbox presentation by default (`D1_PRESENT`), and
input is sampled every 1 ms.

Note: one of ~10 runs with stdout piped through a timestamper never started the
bootflow (main loop ran, no state changes). Not reproduced since; watch for a
start-up race.

## 2026-10-12 — Replacement backend: sign-on, content manifest, package registration

`backend/` (Rust, `d1-backend`) answers the online services; d1-native routes them
to it (`D1_BACKEND`). The bootflow now runs, with our own server only, through
`account_signin`, `content_check` and `package_registration` to `bap_signin`.

- **PSN token**: JSON with `scope` and an `id_token` (JWT-shaped, unchecked); used by
  DemonWare's `bdAuthPS4::handleGetAccessTokenReply` (`0x122C070`).
- **Sign-on** (`POST /SignOn?platform=orbis&build=56578.17.04.12.1251.evil`):
  protobuf both ways. Bungie messages are "schematized": a generic decoder
  (`0xA2020`/`0xA17D0`) driven by tables of 23-byte field records
  `{u32 field, u8 kind|type, u8 pad, s8 flag offset, u32 size, u32 max count, u64
  nested schema/default}` (kind: 0x00 required, 0x10 optional, 0x20 repeated, 0x30
  custom callback; type 0 varint, 2 fixed32, 4 bytes, 5 string, 6 message). Schemas
  can be dumped automatically. Response (`0x1910CC0`): field 1 type (0 success,
  1 denied/offline, 2 queued, 3 offline), 2 success {session keys, security token,
  expiry, next server IPv4/port}, 4 client_config {cookie, social id, engine config
  stream}, 5 silo id, 6 content version, 12 server clock, 13 environment.
- **Engine configuration** rides in client_config field 3: `u32 0x123456`, then
  `{u32 id, value}` pairs ending with id 0, applied by a 40 KB switch (`0x1033F80`)
  into the "Engine Configuration" global. Id 100 = content manifest URL, 101 =
  expected manifest GUID, 102 = URL suffix.
- **Content manifest** (`0x2B0980`, schema `0x1911470`): signature-checked only
  when the byte at `0x18DC974` is set; d1-native clears it with `D1_BACKEND`.
  Field 3 lists the patchable packages that `package_registration` (`0x79E740`)
  registers; registration (`0xD6300`) verifies each package header's own RSA
  signature and requires header u16 `0x04` == entry field 3 (package id) and header
  u64 `0x08` == entry field 4, so the backend reads both from the package files.
  With 405 packages (newest generation of each id, English) registration passes.
- Packages are staged locally as sparse files holding only header and tables
  (registration reads 0x140 bytes of each); full files are fetched as the game
  reads them (`D1_FILE_LOG=2` logs the first read of every MiB).

Next gate: `bootflow:bap_signin` — the BAP protocol (address from the sign-on
response; nothing has connected to it yet).

## 2026-10-12 — settings file, v-sync and Discord presence

- `<data>/d1-native.cfg` (settings.cpp) holds window size, fullscreen, v-sync, fps and Discord
  options; env vars override. V-sync maps to the swapchain present mode: on = Fifo,
  off = Mailbox (default), off-tearing = Immediate. F11 / Alt+Enter toggle borderless
  fullscreen. Verified under Xvfb: 1600x900 window, fullscreen start (1920x1080 drawable),
  F11 back to windowed, present mode logged.
- Render resolution: reporting 3840x2160 from `sceVideoOutGetResolutionStatus` still gets
  1920x1080 video-out buffers and render targets, so the output scales to the window and the
  internal resolution needs a patch in the engine's render-target setup (to find).
- Discord Rich Presence speaks Discord's local IPC protocol directly (handshake op 0, then
  SET_ACTIVITY op 1 frames on `discord-ipc-N`) from a worker thread; no SDK. Activity text
  comes from the world-controller state machine (hook on the transition step 0x783AC0,
  state at obj+0x1B0, names at 0x1945340). Verified against a fake IPC server: handshake,
  then "At the title screen" → "Signing in" as the bootflow advanced. Needs an application id.

## 2026-10-12 — Windows build

- d1-native, the temporary renderer and d1-backend cross-compile for Windows (llvm-mingw;
  Rust x86_64-pc-windows-gnullvm). Verified under Wine (+ lavapipe): boots to
  `bootflow:bap_signin`, renders the Bungie logo and Signing In screen, starts its own
  backend from its folder. Details in native/README.md.
- Single-folder layout: d1-native.cfg / logs / data/ / game/ next to the executable.
- Start-up hang root cause: `sceNpRegisterStateCallback` returned 1; the NP toolkit
  (0xFA7E10) treats non-zero as failure, its thread (0xF90B30) tears down and signals the
  main thread, which waits forever if it had not started waiting yet. Returns 0 now.
- ENGINE OOM in content_check root cause: `sceAppContentGetAddcontInfoList` (called by
  0xBBE60 as count-then-fill) was a logging stub that never wrote the count, so the add-on
  count was stack garbage (once 862 million entries x 0x18 = 19 GB, heap id 45). Implemented
  with the other AppContent / PlayGo / DiscMap calls that return results through pointers.
- LLVM's `__builtin_setjmp` restores a wrong frame pointer with the Win64 frame layout;
  thread exit uses a small assembly entry/exit pair instead (`d1_call_guest_exitable`).

## 2026-10-12 — bap_signin: package generations, POSIX sockets, BAP transport

- **bap_signin** (handler vtable 0x1945D90, update 0x799A70, sub-step at handler+0x30) runs
  21 steps: unload bootstrap-unpatchable, load the package sets "client_bootstrap_patchable"
  (3), "client_startup_globals", "investment_assets"/"investment_globals" (6, 7) through the
  package manager at 0x26C93B4 (8 x {state, handle, tag}; 0x752F10 request, 0x7536F0 status),
  then connects to BAP (0x799FA0). Sub-steps are logged ("bootflow: bap_signin step a -> b").
- **Stuck at step 12** (loading set 3, tag 0x80AE4000): newer package generations keep
  blocks in older generation files (block `patch_id`): ps4_client_bootstrap_patchabl_0172_5
  has 150 blocks in _5 and 46 in _0/_1/_2/_4, its first entry in _0. The loader only opens
  files the content manifest registered, and the backend listed only the newest generation.
  Listing every generation (English + neutral: 1392 of the client's 1500 slots) fixes it;
  steps 12-21 then complete. (Global resource loads go through the simulation queue as event
  0x4E, applied by 0x34B920; D1_BYPASS=localres forces the local path at 0x34A278 but is not
  needed.)
- **BAP address**: sign-on field 2.6 is the IPv4 bytes as a little-endian u32 (127.0.0.1 =
  0x0100007F); big-endian showed up as 1.0.0.127.
- **POSIX sockets**: BAP (c_network_server_bap_connection, 0xB2Exxx-0xB33xxx) and DemonWare
  use libkernel `socket/connect/select/recv/send/setsockopt/close`, which were logging stubs
  returning 0. Implemented (FreeBSD constants, BSD sockaddr, fd_set of 64-bit words; `close`
  routes sockets to the network layer).
- **BAP transport** (states: _acquiring_server, _connecting, _listening, _channel_starting,
  _authenticating, _setup_primary_register_subscriber, _setup_primary_register_relay_client,
  _connected): TCP; every message is an envelope `u8 version (1), u8 kind (1 = plain,
  0/2 = signed/encrypted), u32 big-endian size` (0xB2FA10), then a signature (0xB2FC70)
  and payload. In _channel_starting the client queues a channel-startup request (0xB336F0:
  type 5, message 0x1E, a key "DESTIN\x94\x15" + 120 random bytes) and polls recv(6) for
  envelopes; nothing is sent yet (update_sending 0xB2F3D0). Next: the send path and the
  server's first message.
- Research tools: D1_COUNT=<offsets> counts calls to game functions; D1_FILE_LOG=3 logs
  every read; d1-native waits for the backend's port before booting.

## 2026-10-13: BAP authentication, investment sign-in, profile setup

- **Secure hello (0x19 -> 0x1A)**: payload `u32 BE L | IV[16] | AES-128-CBC/PKCS#7 | HMAC-SHA256[32]`,
  MAC over `[0, L-28)` (length prefix included). AES key = sign-on success field 2, HMAC key =
  field 3 (0xB34F70). Plaintext = 12-byte nonce + 16-byte channel key (0x6CF80).
- **Channel**: AES-128-GCM (libtomcrypt; 0x6CD20 encrypt, 0x6CE20 decrypt), no AAD, 16-byte tag,
  nonce per direction incremented little-endian after each message. The client flips byte 11 of
  its *send* nonce. Kind-1 envelope = tag + ciphertext.
- **Message ids** come from vtable slot 0 of each `c_investment_bap_message_*` class (slot 1 =
  header class). 121 queuez_register, 302 register_relay_client, 12/14 (un)subscribe and 250
  echo all take empty responses (`id + 1`).
- **Response matching (0xB30960)**: a response is matched only against the *oldest* outstanding
  request in each send queue. One unanswered message (e.g. 32 user_message or 21
  purchased_offers) blocks every later reply in that queue. Answer everything, in order.
- **World server messages (10/11)**: MSB-first bitstream `u16 id | struct | has_extra (u16 len +
  bytes)`. The structs are serialized from the engine's runtime type descriptors (reader
  0x101EB30, kind handlers 0x19131B0). backend/data/investment_schema.json is a dump of the
  message table, the family slot table and every reachable type, taken from the running
  client with gdb.
- **Sign-in**:
  - 0x1F7 response: {status, account id (must be non-zero, kept in the account slot), i32,
    i32, family-5 root object whose soid must be 0x7FFFFFFFFFFFFFFF}.
  - 0xCE {family, root} subscribes; its response's extra blob is a queuez update (same format
    as notification 123) carrying the family baseline. Family 3 = account summary
    (0x80801951 + up to 10 character summaries 0x80801954).
  - Family 4 (profile, 0x80801803) is pushed as notification 123 once the client has moved it
    to replication state 2. investment_signin waits for it (account slot ready flag, 0x586970).
- **Queuez update**: `u32 BE count | per family: u32 type, u64 root, i32 version, u8 flags
  (bit 0 baseline), u32 n | per object: u32 type hash, u64 soid, u32 len, bitstream`. The first
  member of each object must be its soid.
- **profile_setup**: brightness / screen bounds / third screen. Each finishes with a
  "completed" event (0x7A02E0). `D1_BYPASS=profile` completes them for headless tests.
- **Renderer**: shadPS4 lacked V_CMP_CLASS with a quiet-NaN-only mask. Fixed by
  native/renderer/patches, which are applied to copies in the build tree.
- **Status**: reaches bootflow:prepare_for_orbit with a stable BAP connection.

## 2026-10-13 (later): character select to orbit

- **prepare_for_orbit** loads the orbit package sets, then enters character:signin.
- **character:signin** (0x7A1AF0):
  - With no characters it goes to step 6, the creation screens (UI 0x1D).
  - Otherwise it goes to step 5, select (UI 0x1C).
  - It finishes when the account slot has an active character. That is the profile's +0x68
    id, backed by a family-4 slot-1 object 0x80801743 (0x586510 / 0x586970).
- **Character creation**: 0x1F5 request 0x80801860 {race/gender/class (3 x i8), appearance
  0x8080181A, 17-byte block}. Response {status, character id}.
  - The backend stores the request (`<data>/backend/account.json`), answers with the new id
    and pushes account + profile baselines.
  - The summary (0x80801954) and the active character (0x80801714) both start {soid, rgc,
    appearance}.
- **Voice**: the game finds voice port records by the ids sceVoiceCreatePort returned and
  dereferences the lookup unchecked (0xB49210). The ports need real ids.
- **PSN web API**: d1-native forwards every libSceNpWebApi request to the backend as
  `<METHOD> /npwebapi/<group><path>`.
  - The fireteam session needs sessionInvitation `POST /v1/sessions` -> {"sessionId"}.
  - Presence and friend-list calls get `{}`.
- **More BAP**:
  - 23 account id translation: bitstream, u16 count, from/to types (7 platform id, 0xFF
    membership id). The reply repeats the request, then appends the to-list.
  - 18 client config: protobuf 0x15B67E0, {1 cookie, 2 id}.
  - 12 subscription {u8 family, u64 BE root}: acknowledge, then push that family's baseline.
    Families 0 and 2 (rooted at the account) get empty baselines for now.
  - 0xCD returns the family-5 root like 0x1F7.
- **Status**: with a character on the account, the headless run reaches setup:orbit (the
  Director).

## 2026-10-13 (evening): activity host, into the prologue world

- **AH discovery**: BAP 16 → 17 (16 bytes: echoed u64 id, IPv4 network order, u32 BE port).
  The client opens a second BAP connection ("FAH") with the same handshake.
- **Host startup**: request 6 kind 3 (0x55BD10: raw 0xE0C-byte struct, two length-prefixed
  blobs at +0 and +0x202; the first holds the activity index and insertion point as i16
  +0x8000). Response 7: kind 2, u64 BE AH id, 0x80 bytes.
- **Messages**: client → host is notification 8 (header + u64 target id; payload
  `[1][u32 type][u32 len][u32 0][data]`). Host → client is **bap_to_client 9** (base header,
  payload `[1][u64 id][u32 type][u32 len][data]`, decoder 0x55F2C0). Notification 100 is
  only relayed by the client to the service named in its header. Host types are dispatched
  through 0x1910480; payloads are engine-type bitstreams (0x2A4AC0).
- **Join sequence** the client accepts:
  - 4 join result (echo identity, nonce must match, result 0)
  - 0 entity indices (384-word bitmask)
  - 11 membership. It is applied as an update (0x2C9AE0): a "present" bit, then 0x808009ED,
    with players (identity + properties block from the join request), valid-slot masks, and
    the host-tabulated region table (region 0 with the player's transition token 1)
  - 1 instance state (0x80800E76). It carries:
    - valid flag
    - bubble count (+0x10, must equal the scenario tag's +0x48 count: 22 for the prologue)
    - per-bubble slice-set index (+0x14, 0 = first)
    - activity checksum (+0x5C = u32 at scenario tag data +0xC: 0x8FE07299)
    - details +0x60, holding the activity index (+0x620), insertion point (+0x622) and
      scenario name (+0x628, "act_cosmo_m0_highway")
- **Keep-alive**: the client drops a host it hears nothing from for 20 s (connection +0x1EF8).
  Host type 27 (sync token, echoed in client type 28) every 5 s.
- **Purchase prerequisite**: the world transition evaluates `f[0x1A3] || f[0x1B8]` (scope-0
  flags), now set true in the profile overrides.
- **Result**: the world changes to act_cosmo_m0_highway, the initial slice set (PRV00.00)
  precaches and switches, and the player spawns (simulation authority is local; a unit is
  assigned).
- **Remaining gap**: loading task 9 (0x7965A0) also needs the current activity-mode
  reference (client reference type 0x10, byte +0x1AC). That reference still points at the
  Cosmodrome ambient activity's tag 0x80CD0C34 (value -1), not the prologue's.
  D1_BYPASS=spawn completes the task once the player has a unit. With it the client goes
  through physics_join into **activity:in_world**.

## 2026-10-13 (night): native keyboard and mouse

The game has no keyboard or mouse code (imports are only scePad* and sceImeDialog*;
"keyboard" in the binary is the on-screen keyboard and a crash-screen debug input). It
does have a clean input layering, reversed statically from the scePadReadState call site:

- **Pad**: `gamepad_poll_all` 0xAE1E0 -> `gamepad_poll` 0xAE0C0 (scePadReadState) ->
  `gamepad_state_update` 0xADC00. Engine gamepad state is 0xC0 bytes per pad (pad 0 at
  the global 0x1AD40F0): triggers +0/+1, per-button held counters, sticks as s16 at +0x44
  lx, +0x46 ly (up positive), +0x48 rx, +0x4A ry, touch points, motion.
- **Input abstraction** (`c_input_abstraction_game_system`, globals 0x273ED40, per player
  0x300 at 0x273EFE0 via 0x928560): `input_abstraction_update` 0x926910 copies the sticks,
  applies the per-player dead-zone mode and maps buttons to abstract actions. Default
  turn speeds per player: 2.0944 rad/s yaw (120 deg/s), 1.0472 rad/s pitch (60 deg/s).
- **Player control** (`c_player_control_game_system`, globals *0x273EB28, 0x1A0 per slot
  at +0x20): `player_control_update` 0x91EE90 builds each local player's unit action.
  `player_control_update_player` 0x91B500 does look and move: sticks -> floats (0x926320),
  southpaw/legacy swaps, response curves, look rate (0x928670: yaw = state[+0x2CC] x
  turn_speed[0], pitch = state[+0x2D4] x turn_speed[1]), aim assist, curve limits and
  zoom scaling (0xBD3740 magnification, 0xBD3A50 per-weapon look scale), ending with
  **action[5] = yaw_rate x dt, action[6] = pitch_rate x dt** (radians; +yaw turns left,
  +pitch looks up). Look is locked while player_control_globals +0xC bit 0 is set or game
  time is paused (0x591B30).
- An externally driven mode exists: with input state +0x2A0 set, +0x2C8/+0x2D0 are
  per-frame deltas (divided by dt in 0x928670) and the stick pipeline is skipped. It is
  what simulated input uses.

**d1-native mouse look** hooks 0x91B500 and, after the game's own math, adds raw mouse
counts x `mouse_sensitivity` (Source scale, 0.022 deg/count) to action[5]/action[6], scaled
by the same zoom slowdown the game applies to the stick (`mouse_zoom_scale`). The mouse
therefore skips stick quantization, response curves, turn acceleration, dead zones and aim
assist; a controller keeps working alongside. Counts come from SDL relative mode on raw
input without OS acceleration, accumulated by the 1 ms window loop and drained by the hook,
and counts older than 250 ms of not-running player control are dropped. Keyboard keys and
mouse buttons map to the PS4 buttons (README). Headless check (`D1_MOUSE_TEST=40,-10
D1_MOUSE_TRACE=1`, saved account, `D1_BYPASS=...,profile,spawn`): from activity:in_world
on, every player update adds -0.0307 rad yaw / +0.0077 rad pitch (sensitivity 2) with look
unlocked and no zoom.
Runtime check of the effect: the slot's desired facing (player_control_globals +0x20 +
slot x 0x1A0 + 0x18 yaw, +0x1C pitch) moves by exactly the injected delta every update
(yaw 0 -> 6.2525 -> 6.2217 ..., i.e. -0.0307 rad per frame wrapping at 2pi; pitch +0.0077),
so mouse counts reach the aim 1:1 with no smoothing or acceleration; mouse right turns
right, mouse up looks up.

## 2026-10-14: audio, unlimited frame rate, intro skip, and why the world is black

- **Audio**: the game opens one sceAudioOut port (1024 frames, 48 kHz, format 7 = float
  7.1 "std" order: L R C LFE back side; corrected 2026-12-21, this said side back) and Wwise mixes everything in software; no AJM
  codec instance is created through the intro cinematic. d1-native now plays that port
  through SDL (device downmix), paced by the device queue (~3 buffers).
- **Frame rate**: pacing and tick length share time-control +0x08. The main loop waits
  until last + period (`add rcx,[rsi+8]` at 0x594A3B); game_time (0x591710) runs
  elapsed / period ticks. `fps = 0` (default) NOPs the wait and sets the period to each
  frame's real duration (1-33.4 ms) just before 0x591710: one tick per rendered frame.
- **Intro cinematic**: character:prologue (0x7A1470) step 2 plays it on the cinematic
  player at 0x295C0A0; the game's own skip (Square/Triangle) is gated by world controller
  +0x2E39. `skip_intro` calls the stop (0x33E110) instead.
- **Loading cinematics** are suppressed by design for the prologue launch: the activity
  selection (*0x26BC068) is {kind 1, activity 164, insertion -1} at load (0x766750), so
  prologue intro playback / cinematic exchange / filler tasks are skipped.
- **Black screen in activity:in_world**: the game director (c_game_director, update
  0x8ED0F0) switches to camera type 5, c_dead_camera (vtable 0x1949ED0), every frame,
  because the local player's unit (local player table 0x273EB80 +0xC4, read by 0x9236D0)
  is -1. +0xC0 (player datum) is set; the player never gets a body. The null GPU still
  counts ~440 draws per frame (UI / loading layers), and the software-rendered frames
  are pure black (mean 0). Units are attached by 0x911C50 (player datum +0x644); the only
  caller passing a real unit restores a previous one (0x90E840), so the spawn path itself
  is next. Loading task 9 waits for exactly this unit; D1_BYPASS=spawn hides it.
- shadPS4 texture cache: an equal-address overlap where only the image type differs
  (a 32x32x32 RGBA8 volume where a smaller 2D image lived) hit UNREACHABLE; patched to
  treat it like a tiling-mode reuse (renderer/patches/0002).
- Test bench: lavapipe caps one allocation at 2 GiB and buffers at 4 GiB - 1, below
  shadPS4's 4 GiB sparse arenas (test builds use 2 GiB arenas); the game's BLOCK_DETECT
  thread (0x92A3D0) halts slow runs (D1_NO_BLOCK_DETECT).

## 2026-10-14: internal render resolution

The game never asks the system for a resolution (no Neo/Pro mode, sceVideoOutGetResolution
Status ignored): the GPU device init (0x7E40A0) hardcodes the display size as two
immediates, `mov [r13+0x28F8], 1920` (0x7E40D0) and `mov [r13+0x28FC], 1080` (0x7E40DA),
and everything else sizes from those fields. `render_resolution` (D1_RENDER_RESOLUTION)
patches both: at 2560x1440 video out registers 2560x1440 buffers and the title, UI and
loading screens render at full 2560x1440 with correct layout (the UI keeps its 1920x1080
reference canvas at 0x166EE18 and scales). 3D scenes at higher resolutions still need
checking on real hardware (the software test bench is too slow to reach them quickly).

## 2026-10-14: the player spawns (black screen fixed)

The dead camera came from a chain of three missing pieces of server-side state. With all
three supplied the local player gets a unit in activity:in_world and the director keeps
camera type 4 instead of the dead camera (5).

- **Player definition** (`can_spawn` 0x415700, first gate `0x1192B0(entity) == 0`): a
  player simulation entity's definition (+0x50) is a client reference of type 0xC (16 per
  world, content type 0x80802236, group key 0x4786C0E0 indices 5..20 in the prologue).
  0x1195F0 binds the entity to the reference whose 8-byte id at object +0x258 equals the
  id the entity was created with (+0x18 = membership properties @0xA0; with one player
  that is the character id). The id arrives as data of type 0x808022A5 (0x78 bytes:
  @0 0x80800540 {i32, u32, bool, bool, bool, i8, i8}, @0x10 0x80802619, @0x40 0x80800646
  {u64 id, u8, i8, member list}, @0x70, @0x74) through a content-declared data binding:
  the class's handler table (0x19A35C0: {event hash, handler}) maps 0x3088896A to
  0x409710, which copies it to +0x218 and rebinds players. Nothing in the client
  publishes it, and the activity host's client-reference message (7, 0x29D7E0) only reaches
  objects with a message delegate at +0x108, which these do not have.
- **Spawn-ready flag**: when the local machine is the reference's authority (0x108470 ==
  0), 0x409430 points the active data (+0x1F8/+0x200) at the local copy +0x290, which
  0x4098E0 builds. Its bool @+0x299 (what `can_spawn` reads as `info+9`) is set only while
  the published i32 at +0x250 (0x80802619 @0x28) equals the player's byte at player data
  +0x738 (players at *(0x273EA80)+8, 0x2AF0 each) and 0x77B920 (state 0x7680F0 == 4).
- **Activity lifetime state** (0x10C500, client reference type 0x10, byte +0x1AC):
  states 3 and 6 allow spawning. The object's class (0x4044B0 / 0x4044F0 receive /
  0x404550 publish) copies a published byte into +0x1AC and publishes its own +0x1AD; no
  client code writes +0x1AD, so the value belongs to the activity's script owner.
- **Body** (spawn location found, then `*0x66AE60(player) == -1`, so no object is
  created): the player configuration at player data +0x1660 (0x1098 bytes, body tag
  first) is built by 0x912240 from the player's character data (+0x850: race, gender,
  class, ...; flag +0x613 bit 1), which 0x911850 applies from the character data cache
  (0x58D940 / 0x58DAE0, 20 entries of 0xE48 keyed by character id). The cache follows
  the peer subscription manager (c_investment_peer_subscription_manager, 0x57D1D0),
  whose roster the simulation host enqueues as simulation-queue element 0x2B
  (s_investment_peer_subscription_state, producer 0x58B570 from the investment roster
  0x26BC448, handler 0x104A290). The manager subscribes **investment family 0** for each
  member account; the cache looks up slot 0 0x80801921 {soid = account id, @8 character
  id} and then slot 1 0x808017FD {soid = character id, {race, gender, class},
  appearance, loadout 0x80801855, ...}.

What changed:
- backend: family 0 baseline for the account (peer account + peer character objects).
  With it the client builds the player configuration (body tag 0x80A6A06C for the test
  character) on its own.
- d1-native (`spawn` bypass): publishes the player's id (and the matching @0x250 value,
  valid flag @9) to the first free type-0xC reference through the game's own handler
  0x409710, and reports activity lifetime state 3 while the game has none
  (D1_FORCE_LIFETIME overrides). Both stand in for activity-host state whose delivery path
  is not found yet; D1_TRACE_SPAWN logs every gate.
- backend: engine-type kinds 23 (type handle: presence bit + u32) and 35 (8-byte id) in the
  bitstream codec; client-reference message types merged into the schema.

## 2026-10-14: in-world rendering performance (first pass)

First in-world frames on real hardware (Intel Arc iGPU, 1080p) ran at ~9.5 fps with a
blotchy, posterised, blurred image. What the instrumented software-renderer runs show:

- **Colour-grading LUT churn**: the game binds its 32x32x32 RGBA8 colour-grading volume
  (tile 0x13) as a 32x32 2D array (2 layers at a time) as well as a volume. shadPS4 resolved
  the overlap to the cached volume, found fewer "resources" (a volume has one array layer)
  and freed and recreated it from guest memory on every bind: ~1000 times a second during
  loading/in-world, and every recreation threw away what the GPU had rendered into it.
  Fixed by treating 2D bindings over a volume's slices as a 2D-array view of it (the
  volume is already created 2D-array compatible) and making barriers on volumes always cover
  the whole image (renderer patches 0004, 0005).
- **Write-tracking faults are not the cost**: 0-13 per game frame.
- **Shader compilation**: ~250-460 pipelines on the way into the world; they were recompiled
  every run (the pipeline cache was stubbed out). Now kept in `<data>/shader_cache`.
- The renderer shim used shadPS4's inline fetch-shader path (a debugging path); now the
  stock vertex-input path.
- Open: software-rendered runs sometimes sit in world-controller `cleanup` with tasks
  0x0000400040000000 active (15 s in one run, >25 min in others); not yet explained.
- Open: the in-world image itself (blur/posterisation) is not reproduced locally (the
  software runs reach in_world but present black); the stock-shadPS4 A/B and the prologue
  wake-up effect are still to check.

## 2026-10-15: prologue start point (first tests)

- The client asks the activity host for insertion point -1 ("activity host startup ...
  insertion_point_index=-1"); our host echoed -1 into the instance details (+0x682).
- `D1B_INSERTION=0` (backend, research) answers 0 instead: the player never gets a unit
  (spawn never completes; the camera stays on the pre-spawn transmat glare at the same
  ambient Cosmodrome spot). So insertion 0 is not the car-graveyard start by itself, and
  the start location is not chosen from the insertion point alone.
- `D1_ALLOW_LOADING_CINE` (client, research): the loading cinematics play (cloud descent)
  and the player still spawns at the ambient spot at night: the Ghost revive / dialogue is
  the mission script (activity host), not a loading cinematic.
- Next: log every client -> activity host message during the prologue, and trace the spawn
  location choice in can_spawn (0x415700) to see what data picks the start point.

## 2026-10-15: the prologue's mission structure is in the client packages

Named-tag tables of all 1,395 packages: 748 unique named tags. Each activity has a plain
tag (class 0x808008BA, e.g. `act_cosmo_m0_highway`, 72 bytes) whose two children are its
`:scenario_client` (0x80800616: 22 bubbles, class 0x808008F0) and the loading-cinematic
table (0x80800499: `spaceflight_filler`, `spaceflight_out`, `same_dest_filler`). No
separate server tag hangs off the scenario.

The activity package (`ps4_cosmo_activities_activity_025c`, patch 5, 8,192 entries, all
decoded with Oodle 3) carries the mission graph by name:

- **Class 0x8080076E** (55 tags, ~6.5 KB each): the mission's object table: phases
  `cosmo_m0_phase00_highway_intro`, `phase00_highway`, `phase01_breach`, `phase01b_breach`,
  `phase02_graveyard`, `phase03_hangar`, `phase04_outro`; per objective
  `._player_objective`, `._incoming_sequence`, `._completion_sequence`, `._nav_point`,
  `._trigger_volume`, `._player_trigger`; cinematics `pf_104_res._cinematic` /
  `pf_104_res_fp` (phase00_highway_intro: the resurrection), `pf_104a_pwr`, `pf_105_cto`;
  per-phase `globals`, gating `tg_m0_gating` / `sv_m0_gating`.
- **Class 0x80800861** (entity resources): named trigger volumes and sequences,
  e.g. `tv_player_rez`, `tv_ghost_scan`, `tv_first_obj`, `seq_d_o1_10` ... `seq_d_o5_30`
  (dialogue per objective), `seq_fallen_*`, `seq_ambush_*`, `tv_music_*`.
- The client binary has none of the objective suffix strings (`_player_objective`,
  `_incoming_sequence`, ...).

Open question: whether the logic that connects these (trigger -> sequence -> objective
-> next phase) is also data here (some other class referencing these objects), or only
existed in the activity host. Next: find what references the 0x8080076E objects and
decode that class.

## 2026-10-15: activity host message catalogue, script channel, object kinds

**Message names.** The pointer table at 0x1910760 names every activity message type in
order (0 `entity_slots_allocated`, 1 `global_activity_state`, 2 `world_globals_state`,
3 `join_request`, 4 `join_result`, 5 `sensor_auth_update`, 6 `sensor_sense_update`,
7 `sensor_message`, 8 `request_activity_host`, 9 `start_activity_host`,
10 `start_activity_host_response`, 11 `replicate_membership`, 12/13 peer reservations,
14 `peer_leave_request`, 15/16 keepalive, 17 `activity_client_request_state_refresh`,
18 `incident`, 19/20 entity indices, 21 `client_authoritative_data_update`,
22 `client_identity_update`, 23-32 entity-slot authority, 33 `process_debug_command`,
34 `debug_request_migration`, 35 `connectivity_failure`, 36 `membership_acknowledgement`,
37 `send_client_heartbeat`, **38 `script_state`, 39 `script_event`,
40 `request_script_updates`**, 41 `bug_claw`, 42 `advance_replication_epoch`,
43 `reservations_failed`, 44 `report_lag_switch`, 45 `connection_quality_report`,
46 `speculative_migration`, 47 `high_water`, 48 `refresh_inspirations`). The numbering
matches the types the backend already uses (4, 11, 1, 27/28). The client handles host
types {0,1,2,4,5,7,10,11,18,23,24,27,29,38,39,42,43} (table 0x1910480: {type, handler}).

**Script channel.** `script_state` (38, handler 0x29DE50) payload type 0x808052E5:
u32 count (10 bits) + up to 512 entries 0x80800D22 {u32, u32, u32, i32 value}.
`script_event` (39, handler 0x1019600) payload 0x80800C0A -> 0x808009A6 {u32, u32, u32,
u8 (2 bits), u8[256]}. Payload type ids are registered at start-up (0x2697F80,
0x269AD80; read with D1_PEEK). So the mission script runs on the host and only its
variables and events reach the client.

**Engine type layouts.** 4,088 compiled type layouts sit in eboot.bin (field block:
u64 count, u32 type id, u32 size, ...; tools/d1_engine_type_layout_scan.py). Content tag
classes (0x8080076E etc.) are not among them (the client parses those with fixed code).

**Object kinds** (class 0x8080076E object table, tools/d1_activity_object_table.py):
0x3c phase, 0x3b script object (objectives, `utils`, `nightfall_controller`), 0x3a trigger
volume, 0x1d player trigger, 0x2c nav/attach point, 0x20 player objective, 0x05 sequence
(incl. `_dialog_sequence`), 0x04 object/door, 0x3d object/squad, 0x37 array.

**Incidents / Xetrov.** The client's incident system (74 classes: kill, player trigger,
sequence, insertion point, resurrection, activity complete, ...) reports gameplay events;
`client_to_xetrov` messages carry them to a service named Xetrov ("vortex" reversed).

Status: no script code found in the activity package so far (name-hash search hits were
Wwise audio; classes 0x80800734 / 0x80801AD7 / 0x80801A6A not decoded yet).

## 2026-10-15 (evening): every engine type, every field kind, more host messages

- **Schema**: the 4,088 layouts scanned from eboot.bin agree exactly with all 515 types the
  backend schema already had (dumped from a running game); the other 3,573 are merged into
  `backend/data/investment_schema.json` (4,137 types).
- **Field kinds** (per-kind decoders, table 0x1913060): 0/17 nothing; 2 bit; 3-10 ints;
  11 f32, or `p2` quantized bits when 0 < p2 < 32 (0x72C20); 12 64 raw bits; 13 point3d
  (0x2CA900: 3 x 32 bits; a quantized form exists behind flag 0x267FB28, 0 at run time);
  14 vector3d (bit zero, else 19-bit direction + 16-bit length); 18/20/21/22/23 bit +
  u32; 19 bit + u32 + 6 bits; 24/25 variant (6-bit kind, then that kind); 26 128 raw bits;
  27/28 bit, then bit ? (u32, u32, 12 bits) : 192 raw bits; 29 optional (u32, 6 bits) +
  128 raw bits; 34/41 typed value (type handle 0x80800046, then that type); 35 8 bytes.
  15 and 16 (rare) not done. Both decoders (backend Rust, tools/d1_engine_type_decode.py)
  now handle these.
- **Host message payloads** (type ids registered at start-up, read with D1_PEEK):
  0 `entity_slots_allocated` 0x80800D64, 1 `global_activity_state` 0x80800E76,
  2 `world_globals_state` 0x80800DC1 = {bool, f32} (handed to the world interface,
  0x2409E0), 38 `script_state` 0x808052E5, 39 `script_event` 0x80800C0A.
- `world_globals_state` {true, 0.35} (backend `D1B_WORLD_GLOBAL`) did not change the
  prologue's lighting (still night).
- Client -> host payload candidates by exact-fit decoding: 6 `sensor_sense_update`
  0x808024D0 or 0x8080306A; 18 `incident` 0x80801802 / 0x8080181B / 0x8080184E (two u64
  + 0x8080097D) or 0x8080198E; 47 `high_water` and 37 heartbeat 4-5 candidates each.
- The "activity mode" client reference (type 0x10) the spawn waits on is
  0x80CD0C34, an entity resource (class 0x80800861) in the Cosmodrome **ambient**
  package (`ps4_cosmo_ambient_activityonl_0268`). The prologue's own script objects
  (phases, objectives, ...) never get instantiated: they are host-side entities, and our
  host creates none, so the client runs on the destination's ambient (patrol) content.

## 2026-10-15 (night): mission objects in the client, and what is missing

**Client references are the mission objects.** `D1_TRACE_REFS=<secs>` (native, research) logs
the client-reference groups and every reference by type. In the prologue world the
reference types are exactly the object kinds of the content units' object tables
(0x3c phase, 0x3b script object, 0x3a trigger volume, 0x1d player trigger, 0x2c nav point,
0x20 objective, 0x05 sequence, 0x06 cinematic, 0x37 array, 0x3d object, 0x04 object, plus
0xc player definitions x16, 0xf, 0x10 activity lifetime, 0x11, 0x22, 0x27).

Groups (manager ints from [5], 5 per group: key, flags, defining tag, count, start):
0 `96e0a5e5` (93 refs, no tag; declared by content units 0x80CB905A and ambient
0x80CD0252), 1 `992bb471` (95 refs, tag 0x80CC0500; the key is the scenario hash at
+0x08 of `act_cosmo_m0_highway`; the prologue's mission content units declare it at +0x0C),
2 `3c2f5ed5` (21, 0x80A5EA2B), 3 `4786c0e0` (player definitions). Content units
(0x8080076E): +0x08 destination hash (0xB22417AE = cosmo), +0x0C group key.

A reference id is {u32 group key, i8, i16 index}; 0x1071D0 finds the group, adds the
index to its start and returns the entry (manager +0x520 + e x 0x38: object handle,
offset). Message 7 (0x29D7E0) then hands a typed value to the object's delegate at
+0x108 (0x353340) if the entry is bound.

**Bound vs unbound.** Bound entries have handles 0xSSfa20NN: low 16 bits 0x2000+ = the
client's entity index range (8192..). Objectives, sequences, trigger volumes and nav points
are bound (the client spawned them). All 7 phases, all 16 script objects, 3 of 4
cinematics (incl. `pf_104_res`), most player triggers, arrays and kind 0x04/0x1c/0x1e
objects are unbound (0xFFFFFFFF): host-spawned entities that no one creates.

**Ruled out** (no change to the unbound set, spawn or lighting):
- granting the client every entity index (backend `D1B_GRANT_ALL_INDICES`);
- message 23 `claim_authority_over_abandoned_entity_slots` (payload 0x80800D58 {u8,
  u32[384] mask, i3}; backend `D1B_CLAIM=<u8>,<i3>`) over slots 0..8191 (nothing was
  abandoned: the entities were never created);
- `script_state` / `script_event`: the handlers decode into stack buffers and drop them
  (payload entries are FNV-1 hashes, initialised to 0x811C9DC5 = ""); a debugging channel.

Other payload types: 24 purge 0x80800D10 {i3, u8, mask}, 27 reset authority mask and
29 query mask 0x80800D31 / 0x80800B09 {i32}. 23/24/2 go to the world interface object
*0x264C798 (vtable +0x340 / +0x350 / +0x368).

Next: how host-spawned entities reach a client (the replication path for the host's index
range), starting from where an unbound phase entry gets bound.

**Reference manager code** (manager = *(0x1AD5030 + ctx x stride + pool), ctx 0x25D6FF8):
0x106BF0 creates it ("client_reference_manager", 0x2BE20 bytes), 0x106CE0 clears it,
0x100D5E0 adds a group {key, defining tag: list of 0x10-byte entries with the kind byte at
+0}, entries start unbound (-1, two 0x18-byte slots each), 0x100D2E0 removes a group,
0x100D0A0 / 0x100D210 / 0x1071D0 / 0x100CB80 / 0x100CCE0 look entries up (by
id, by type+index, by handle). 0x1195F0 (player entity -> fireteam reference) is one
binder; entries are bound when the owning entity spawns.

**Sensors.** 0x29F720 sweeps the reference types in a bitmask (*0x2655630; trigger
volumes 0x3a, nav points 0x2c, 0x29/0x2a/0x2d/0x39) and reports bound ones (0x352E30):
these are the client's `sensor_sense_update` (6) messages. With incidents (18) they are the
host's inputs: which triggers the player is in, what happened.

Still open: the transport for host-spawned entities (phases, script objects, cinematics).
The client sends no UDP to the host (only the BAP TCP connection), so either they arrive
over BAP or the client spawns them itself on a signal not found yet.

**Object table index = reference index.** Group 0's entries line up with the prologue
content unit's object table (80CB8165) entry by entry: [0] static skeleton (kind 4),
[1]/[2] `pf_104_res(_fp)._cinematic` (6), [3] first `_player_objective` (0x20), [4]/[5]
its sequences (5), [6] `o_weapon` (4), ... So a mission object's reference id is
{group key, -, index in the object table}.

**No message delegates.** D1_TRACE_REFS now also dumps the delegate block (object +0x108)
of the first bound reference of each type: in the prologue every one is unset
(ffffffff ffffffff ffffffff 0 ...), objectives, sequences, the bound cinematic, nav
points, trigger volumes, player definitions alike. Message 7 (0x29D7E0) skips objects
whose +0x108 is 0 or -1, so in this state it reaches none of them.

**Relay.** The client registers as a NAT relay client at sign-in (302); the relay
(300 initiate / request_relay_connection / nat_punch_relay_intro) is the console-to-console
channel fallback, not an activity host transport.

## 2026-10-15 (late): simulation queue map, cinematics, host incidents

- **Fast test runs**: `D1_WINDOW=0 D1_NATIVE_GFX=off` (no window, null GPU) reaches
  activity:in_world in ~45 s on the 2-core test VM instead of 7-15 min; the software
  Vulkan driver (llvmpipe) had been saturating both cores even with D1_RENDERER_LATE.
- **Simulation queue element types** (definitions at *(0x2689508)[type], classes from the
  RTTI tables; D1_TRACE_REFS logs them): 0x6 entity handoff, 0x7 claim authority, 0x8
  authority change, 0xd machine update, 0x15 activity-client purge, 0x16 advance replication
  epoch, 0x17 global state, 0x18 world globals, **0x19 activity-client incident**, 0x1a join
  result, 0x1b membership, 0x1c entity slots, 0x1d-0x1f activity manager instance
  start/create client/dispose, 0x20 investment activity proxy set activity state, 0x22-0x32
  investment, 0x35 cinematic camera emote, **0x37 cinematic object, 0x38 cache gear, 0x39
  cinematic start/stop, 0x3a cinematic batch request**, 0x40 ghost dialog transmat event,
  0x45-0x4b UI, 0x4f slice-set transition, 0x51 global status, **0x52 player
  resurrection**, 0x53 objective abandon, 0x55 skip cinematic, 0x5c video playback complete,
  0x5d end game (vtables in the log).
- Host messages land in the queue: incident (18) -> world interface +0x348 -> 0xBB2170 ->
  element 0x19; sensor_auth_update (5) -> +0x338 -> 0xBB1C10 -> element 0x13 (world
  interface *0x264C798 = 0x1943F08, vtable 0x19439A0).
- **Incident payload** 0x8080097D (host and client): {u5 count, u12 kinds[25]},
  {u1, {u5 count, u32[25]}}, {u9 length, u8 blob[500]}; kind-specific metadata is packed
  in the blob.
- **World cinematics** (0x7652E0 applies element 0x39: payload {u32 id, i8, u8 flags};
  flags 0x21 start, 0x31 start first person, 0x2 stop, 0x51 play the prepared slot).
  The registered list (*0x26AFEF0: count @+0x1350, entries @+0x1320 + 0x38 i) is empty in
  the prologue world. These are the world controller's loading cinematics: with
  D1_ALLOW_LOADING_CINE the prologue loads "the intro and filler cinematics" (log), plays the
  spaceflight cloud descent, then "Timeout entering the prologue-filler (given 900 ticks)".
  The client's own prologue step 4 (0x7A1470) writes the selection {kind 1, ...}, so the
  suppression is retail behaviour; these travel cinematics are not the resurrection
  (`pf_104_res` is a mission object, kind 6, group 0 index 1, unbound).

Next lead: what the client does with a host incident (element 0x19 apply) - incidents have
cinematic, sequence, resurrection and insertion-point metadata kinds.

- Host incidents (element 0x19, apply 0xBB26A0 -> 0x2A20C0) go to the incident game system
  (vtable +0x98): announcements / heat / rewards, not cinematics.
- The client has no phase, script-object or encounter-script classes (RTTI): the mission
  logic and the host-spawned objects' code existed only in the activity host.
- Membership (0x808009ED) does not serialize the host id (+0x5020); "the AH has not
  acknowledged this" is not fixable through membership.

Where this leaves the activity host: its inputs are known (sensors, incidents); the client
systems a mission drives are present and reachable through the simulation queue (cinematic
object/start-stop 0x37/0x39, player resurrection 0x52, ghost dialog / transmat 0x40,
objectives, slice-set transitions); the original transport for host-spawned entities is not
found (no UDP to the host; possibly the NAT relay channel + replication protocol).

## 2026-10-15 (night): probe - how a host machine's entities would reach a client

- Simulation **views** are per remote machine: the domain membership watcher (0xBA3770)
  creates a view for a machine id in the domain only if that machine is a peer of the
  network session (session 0x75F130, state +0x8C48 in 4..9; machine records 0x168 bytes at
  membership +0x30) with a connected channel (0xAF8D60 entry +0x1CA8 == 5). Views establish
  with a signature check ("view ... signature didn't match our local, dying").
- So a host that owns entities must be a **session peer with a channel**: the stack is
  UDP -> Demonware secure transport (bdSocketRouter, bdSecurityID / bdSecurityKeyMap,
  bdCrypto*) -> Bungie channel (connect request/response, channel ids, sequences; 149 log
  strings; NAT relay fallback) -> network / managed session membership (~400 log strings,
  44 classes) -> simulation view -> replication (entity database / event manager /
  control / player views, 12 classes).
- The client contains both ends of every layer (consoles replicate to each other), so it
  is reversible from the binary; the security layer can be hooked in the runtime rather
  than reimplemented. The same stack is what console-to-console co-op needs.

## 2026-10-15 (night): co-op path, step 1 - the PSN session data

The fireteam's PSN session (`POST sessionInvitation/v1/sessions`, multipart) has three
parts; the backend now keeps them per session (and writes them to `<data>/sessions/<id>/`):
- `session-request` JSON: `{"availablePlatforms":["PS4"],"sessionMaxUser":1,
  "sessionName":"Destiny Fireteam","sessionPrivacy":"public","sessionStatus":"",
  "sessionType":"owner-bind"}` (max 1 user in the prologue: the opening mission is solo);
- `session-image` (42,882 bytes);
- `session-data` (78 bytes), what a joining console reads:
  ```
  5d6dc3f3 3303e021            8-byte id
  0a00020f 0c02                10.0.2.15:3074 (host address)
  00ff 00ff 0000 00ff 00ff 0000
  0a00020f 0c02 02d1           address again (+ 0x02d1)
  00000001 0200 00000000
  48401dff63af4ed14cc8a24e84035570   16 bytes: security key (DemonWare)?
  ```
Between two real clients the secure transport (layer 1) is DemonWare's own code once the
joiner has this blob; what the services must provide is the session data, the invitation /
join flow, and a network path between the consoles.

## 2026-10-16: co-op path, step 2 - how a player joins a friend

Two clients on one backend (A lizardpeter 10.0.2.15, B guardian2 10.0.2.16) now see each
other as PSN friends, publish presence game data, and B can start a join to A. Findings:

- **Session lookup** (join manager state 2, 0x57AA70) reads the target's family 7 (session):
  slot 0 0x8080192C {account id, slot-1 soid}, slot 1 0x80801899 {soid, {78-byte session
  data, net version 0x5001}}. The 78 bytes are the presence game data (base64; the PUT body
  is NUL-padded JSON, which the backend first failed to parse).
- **Joinability** (0x955EF0 -> bits, highest bit's message from table 0x193F4C0, reported by
  0x57B160) reads the target's family 2 status object 0x80801810 {u64, i16 @8, i16 @10,
  i8, 0x808016F8 @16, 0x808018DB @36}: +0x24 max fireteam size, +0x25 max in a limited
  activity, +0x26 privacy (0 open, 1 friends: 0x1000, 2 invite: 0x2000, 3 closed: 0x10000),
  +0x27 flags (0x8/0x10/0x20/0x40/0x4000). Max 0 gave 0x4 (full); the backend now publishes
  {3, 3, 0, 0}. Joiner-side bits: 0x40000 net version mismatch, 0x20000 already in that
  session, 0x80000 / 0x100000 joiner's activity state (*0x26CA078 +0x1B0) 0x1C..0x23 /
  >= 0x24 unless (*0x281D300)[0] or [1], 0x8000 the joiner's "no joining" flag.
- **Two join paths.** The in-game roster's join (0x579EA0, sim element 0x24) is refused
  from inside an activity (0x100000). The PS4 system UI's "Join" is the other path: system
  service event 0x10000002 (session invitation; param 0x8C bytes: session id char[45] @0,
  invitation id @0x30, flags @0x70 bit 0 = from an invitation) -> 0x295460 copies it to
  0x26535D4 -> internal event 0x24 -> 0x2B4270 -> 0x2B4600 reads the PSN session
  (`GET sessionInvitation/v1/sessions/<id>?fields=@default,members` and `.../sessionData`)
  -> 0x2B4AF0 checks it -> event 0x25 -> join store 0x266D5E8 (pending, session data
  @0x266D5EA, identities) -> join manager 0x57A260. That path sets the "joined from the
  system" flag ((*0x281D300)[1], 0x774F50 on entering the world) so the activity-state bit
  does not apply. d1-native now queues system events (sceSystemServiceGetStatus /
  ReceiveEvent) and D1_JOIN_TEST joins this way (D1_JOIN_VIA=roster for the roster path).
- **PSN session ids** must look like `XXX-XXXXXXXX-XXXX-XXXX-XXXX-XXXXXXXXXXXX` (hex, parsed
  by 0x2E9B10, formatted by 0x2E9A70); the backend's UUID-style ids parsed as zero. Now
  `D1B-<n>-0000-0000-0000-<n>`. The session-info parser (0x2BCC70) requires sessionPrivacy,
  sessionMaxUser, sessionName, sessionStatus, sessionCreateTimestamp, sessionCreator and
  members[{onlineId, platform}].
- **Why B still cannot join A: the prologue.** The activity-selection component (*0x26BC068,
  0x574C00) sets +300 "no joining" from progression state 2838 (0x546F20 -> 0x28CFB0:
  state == 2), and both the system path (message 0x26BC320 in 0x57A260) and the joinability
  check (0x8000) refuse while it is set. Flag 2838 is the new-character flag the prologue
  needs true (backend: character flag slot 673). So a character in the opening mission can
  neither join nor be joined, as in the original game (the session also advertises
  sessionMaxUser 1). Co-op needs characters past the prologue, in a joinable activity.

## 2026-10-16: co-op path, step 3 - first fireteam between two clients

With both characters past the prologue (backend `D1B_PROLOGUE_DONE=1`: character flag 2838
false), sign-in leads to orbit (`setup:orbit_loading` -> `setup:orbit`, ~40 s headless; the
orbit map loader notes "last-orbited-destination is invalid": a client-side cache,
*0x26BC410 +0x40 +0x480, written when an activity is set up, 0x7A9B40 / 0x7AC910). In orbit
B joined A through the system-UI path, and everything after the PSN part is the game's own
networking, unchanged:

1. B reads A's PSN session and data, leaves its own PSN session (`DELETE .../sessions/<own>`)
   and joins A's (`POST .../sessions/<A>/members`);
2. remote join to session id E8171EB4:44D49873, security key from the 78-byte session data,
   host address 10.0.2.15:3074;
3. **DemonWare** (layer 1): NAT traversal INTRO REQ / reply over our UDP routing
   (10.0.2.n -> 127.0.0.n), then DTLS init / cookie echo / ack with the session key:
   "DTLS established";
4. **Bungie channel** (layer 2): connect request, first "temporarily refused
   (unknown-stranger)" (A had not yet seen B), then A's own connect request crosses, both
   establish: "established after 112 ms WITHOUT RELAY";
5. **session membership** (layer 3): A's fireteam session accepts peer #1 (1 of 19 open
   slots), B goes `_joined -> _waiting -> _ready -> _established`, join-complete both ways;
   B disbands its old solo fireteam. Both sides then hold `peers valid: 0x3` until the end
   of the run.

So layers 1-3 need no reimplementation: given the session data, a session invitation event
and a UDP path between the consoles, the clients connect themselves. Next: the fireteam
leader launching an activity (the activity host and the replication layers 4-5).

Test setup (scratchpad tooling, not in the repo): one backend, two headless instances
(`D1_NET_ID` 15 / 16, separate data dirs), `D1_JOIN_TEST=<secs>` on B (now ticked from
sceSystemServiceGetStatus, so it also runs in orbit; the timer starts when the friend appears
in the roster).

## 2026-10-16: launching activities, public regions, fireteams in the activity host

**Launch from orbit.** World-controller states are indices into the name table at
0x165AA27 (0x19 cleanup, 0x1B setup:orbit, 0x1C setup:activity_session_creation, 0x24
activity:in_world; current state *(*0x26CA078 +0x1B0)). The prologue handler (0x7A1470 case
4) launches by writing an activity selection {u8 1, i16 activity index @2, u8 tier @4, ...}
into the activity-selection manager (0x574DC0(*0x26BC068, &sel)) and requesting state 0x19
(0x783ED0); the same works from orbit (d1-native D1_LAUNCH_ACTIVITY=<index>[:secs]).

**Activity table.** Definitions: content globals (*0x26527E8) vtable +0x38 -> block {count,
relptr -> 16-byte entries, relptr @+8 -> 0x100-byte definition}; +0 activity hash, +0x58
relative string = scenario name, +0x88 type tag, +0xA4 activity type (FNV-1 of its name). 653
definitions. The scenario name's named tag (class 0x808008BA) has its `:scenario_client`
child at +0x40 (checksum +0xC, bubbles +0x48); the named entry `<name>:scenario_client` can
name a reused entry in later generations, so the child link is used.
tools/d1_activity_table.py -> backend/data/activities.json (533 with scenario data). Several
gen-0 names were renamed later: Earth patrol `cosmo_patrols_1` (index 8, "does not exist" in
the current packages) is `patrol_deltas_com01` (93); Moon `patrol_accel_com01`, Mars
`patrol_plains_com01`, Venus `patrol_shat_com01`. Story missions also start in the public
region (PUB00.00); only the prologue's insertion point starts private.

**Public regions.** A public slice set needs a region session ("PUBLIC TARGET" activity
client + group session). Pieces the services provide:
- matchmaking configuration (BAP 42 response field 4, schema 0x1942110): {1 general {11
  ints}, 2 public slice sets {1 default record, 2 up to 16 records keyed by (f1, f2)}};
  record {f1, f2, f3 max players, f4 max parties, f5 max matchmade (<= f3), f6, f7}
  (0x59B510 / 0x59A500 -> settings +0x9C/+0xA0/+0xA4). Empty = 0 slots ->
  "too-many-parties". Settings names come from the dump 0xB0DD60.
- region table entry (membership @0x2E48, 0x80800C6F): @8 {u8, i2 ambassador state, i5
  ambassador slot, bool @0x19 "a player reached the matchmaking threshold"}; the slice-set
  manager copies the entry to +0x490 (0x77C3D0 reads +0x499 / +0x4A9). With the bool set
  the ambassador stops searching (searches return no results with nobody else around) and
  spins up a new public activity session (0x769DA0 -> 0x772BD0), whose activity client asks
  the host for a startup of its own.
- every host startup needs its own instance id: the client routes host messages to its
  activity clients by id (two clients on one id: the public one timed out waiting for its
  join result).
With these, Earth patrol loads into activity:in_world in ~50 s headless.

**Fireteams in the activity host.** Members' activity clients join the session host's
instance without a startup; client messages carry the target instance id (u64 before the
payload), so the backend keeps a registry of instances. Before a member's client is
created, the session host sends `request_peer_reservation` (12, payload 0x80800BB9 {u32
request, {count, [identity 0x80800C2D]}}); the member waits for "session host to include us
in the registered peer mask", i.e. for the reservation to appear in the membership. The
backend now reserves slots, pushes membership updates to every connection of the instance,
and a joining member takes over its reserved slot (matched by machine id).
- Machine ids come from the MAC address (sceNetGetMacAddress / sceNetCtlGetInfo 2); a fixed
  MAC made every console 02:D1:00:00:00:01 and a member's join "booted" the leader (it
  found itself in the wrong slot). d1-native derives the MAC from the online id.
- A member that lags behind the leader's life-cycle state too long is booted
  ("invalid_life_cycle_hierarchy" timeout); two instances on two cores are slow enough to
  hit it when the leader launches right after the join.

## 2026-10-16 (later): two players in the same patrol

The fireteam leader (A) launches Earth patrol from orbit and the member (B) follows into the
same world: both reach activity:in_world in one run (~10 min headless, two instances).
What it took beyond the reservations:
- **Membership slot @0x248** (i4, optional) is a boot reason (1 = `debug-command`), not a
  slot index; B in slot 1 was booted by its own client. Now left out.
- **Join timing**: a platform join that arrives while loading (before orbit sets the
  "joined from the system" flag) is dropped with message 0x26BC328; the join test now waits
  for orbit or the world.
- **Citizen join** (B into A's public region): A reports its region session in
  `client_authoritative_data_update` (21; delta-encoded against the previous update,
  0x29D620 -> 0x2C9D20 / 0x2C7FA0, payload type *0x191A300). The description is the region
  session's 78-byte data (8-bit count 0x4E + id, host 10.0.2.n:3074, DemonWare key;
  trailing zero bytes are not sent). The region entry's @0x28 struct carries it (0x808043BC
  count + bytes) and the public host instance (i64 @0xA8). The backend finds the
  description by its shape (until type 21's delta encoding is decoded), links the public
  instance when the ambassador joins it (same activity index; the public client starts
  with insertion point -1), and pushes membership. B then joins A's group session as a
  citizen ("citizen joining to slot 1") and its public client joins the public instance.
- **Intro-screen hang** (headless, ~1 in 4 two-instance boots): the handler's accept
  listener (0x78E950 -> mode UI object +0x21A0) is registered, but the title screen's UI
  (0x9CE1D0) never calls it. The vtable slot (0x1946568) now points to a wrapper that
  re-registers while the flag is clear; with D1_AUTOPRESS (tests only) it also set the flag
  after 20 s (removed: it never helped, see "the title-screen hang is a UI globals package"). Bootload steps are traced (0x79A730).

**Next layer: the simulation's players.** D1_TRACE_PLAYERS logs the machine ids in the
game's player records (*(*0x273EA80 + 8), 0x2AF0 each, machine id @0x620). In the shared
patrol B has [A, B], A only [A]. Players are added by simulation-queue `player_update`
events (0xBAD260, from the dispatcher 0xBB4690), not by the activity membership, which A
does receive (pushed) with both players.

## 2026-10-16 (evening): both players simulated in the shared patrol

A and B now both hold [A, B] in their player records in Earth patrol (ftp30). Three
backend fixes, found by tracing the simulation's player diff (D1_TRACE_PLAYERS):
- **Who makes player_update events**: 0xB9FAC0 (gated by *0x28A5410 and 0x906E00) →
  0xBB6080 → 0xBA6760 / 0xBA6830 diffs the simulation tracker (P = *(*0x2801518); 20 slots
  of 0xE8 from +0x18, mask +0x10, change number +0xC, known peers 20 × u64 @+0x123C) against
  the activity session's membership (session = 0x75F130(handle), state +0x8C48 4..9;
  membership +0x620: simulated mask +0x1C54, identity +0x1C5C, account +0x1CE0, character
  +0x1CE8, peer index +0x1C64). A remote player is only created when (a) its fireteam id
  (0x75F210 "fireteam_from_player": membership slot properties @0xA0) is set, (b) its peer's
  machine id is among the tracker's known peers, which come from the simulation entry's
  peer list.
- **Public instance checksum**: the scenario tag holds one checksum per activity client
  kind (+0xC private, +0x10 public; 0x299B00 indexes by the client's kind). Every public
  client failed "activity checksum mismatch" and never instantiated the public world. The
  host startup blob's byte 4 is the instance kind (1 private, 2 public); activities.json
  now has `checksum_public`.
- **Fireteam id in the public instance**: citizens join the public instance with fireteam
  id 0 (identity member 5 and properties @0xA0) and the private instance id in properties
  @0x18; the host fills in the fireteam id from that private instance.
- **Membership change number** (@0): the simulation entry's peer list (Q + 0x12A78 +
  i*0x18258, mask +0x4C, ids +0x5C) is rebuilt from the membership's peer mask @0x5028 only
  when @0 changes (0xBA3090; built by 0xBA35E0). It was always 1, so a peer that joined
  after the simulation started was never added on the host. Every membership now gets a
  new number.

Still open: the A↔B channel sometimes closes with "connection-overflowed" (A's reliable
window fills while B, starved on two shared cores, is slow to ack); a session host
migration follows. Seen in most two-instance runs before these fixes, not in ftp30.

Next layer, from ftp32 (D1_TRACE_SPAWN now logs each player entity's first spawn check and
every change of its result): each client runs spawn checks only for its own player's
entities (A: 0x..2000 and 0xEC700000, B: 0x..2001 and 0xEC710001, low bits = player index).
The other player's record exists but no entity is checked for it, so the remote player's
entity, which should arrive by replication from its owner, is not created yet.

## 2026-10-16 (evening): entity replication between the two consoles

- **Simulation views** (one per remote machine; entry list *(sim entry + 0x38), 19 slots @+0x118;
  view: machine +0x54, peer +0x5C, channel +0x68, state +0x74, replicating +0xA4) were
  established both ways (state 5) in the shared patrol, but no entity crossed: each side's
  entity database (sim entry + 0x1B0; per index a 6-byte record @+0xB4 (i16 entity record),
  owned mask @+0x120B8) held only its own entities, and the per-view replication object
  (database +0x18 + k*8; +0xC view, +0x28 creations awaiting delivery, decremented by the
  delivery callback 0xB5E000) kept every creation queued.
- The writer (0xB5C530) runs only while the entity database view (sim view + 0xA8) has
  +9 and +0xA set; +0xA is sim view +0xB2, set by 0xBB3EA0 when the domain watcher
  (0xBA32D0 -> 0xBA3770) is called with the peer's bit of the membership mask **@0x5030**
  (0x2A5490), which the backend sent as 0. Now all members are in it: B receives A's
  entities (ftp38: 3 of A's 4) and A briefly held B's one before it went away again.
- Entity indices: each member now gets its own 256-index slice of 8192..12287 (by slot in
  the instance) instead of all members sharing the whole range. Player simulation entities
  are not allocated from it (they are 0x2000 + player index on every machine).
- D1_TRACE_PLAYERS also logs the views, the per-slice entity counts and the replication
  queues.
- ftp39/ftp40: replication runs both ways for the whole session. B holds all of A's
  entities (8192..8195, the last two parented to the second), A holds B's one (8448).
  Both machines show the same player simulation entity handles in the player records
  (+0x4: A 0x..ff2000, B 0x..ff2001), and each side's copy of the other's record carries
  that player's gear tags (0x80A7xxxx). Whether the remote biped is drawn is not checked
  yet (headless runs, null GPU).

## 2026-10-16 (afternoon): first Windows two-player test; why the world stayed black

The user's two-instance run on Windows reached activity:in_world in Earth patrol on both
machines with a healthy channel, but both screens stayed black. Cause: the backend's
D1B_TEST_CHARACTER character had an empty creation request, so the player configuration
(player record +0x850 race/gender/class, +0x85C body tag, resolved at +0x1660) stayed unset
(0xFF / -1) and the player never got a unit (the director shows the dead camera). Headless
runs had hidden it: there the leader used a character made on the creation screens. The
test character now carries such a creation request; with two fresh accounts both players
get units (ftp43). D1_TRACE_PLAYERS logs each record's configuration.

Also seen in that run (not fixed yet): the Destiny 2 pre-order screen comes back after every
dismissal (no server request is made on dismiss), and the director lists no destinations
for the test characters.

### The Destiny 2 pre-order screen: client state round trip

The client reports its own state every few seconds with world server requests 0x2BD
(account: 0x80801716 = {0x8080172C {128 x u64 bit words, 4 x u32}, 0x808017D6 settings
(0x808017F0: subtitles, brightness, ...)}) and 0x2BE (active character: 0x8080193C, which
holds location and loadout-like data). The same types sit in the profile: 0x808018C7
member 5 (+0x80) and the active character 0x80801714 member 7 (+0x2C40). The backend
answered both with an empty status and never put them back in the profile, so dismissing
the Destiny 2 pre-order screen (account words go from [0] to [0x18800, 20, 0]) was undone:
the screen came straight back. The backend now stores both per account / character and
pushes the profile when the account state changes; with that, a rendered orbit run that
presses Circle keeps the screen dismissed (dir3). D1_TRACE_UNLOCK logs unlock
expressions (0x28E590: ops {u8 kind, u32 operand}, 1 flag, 10 unlock value, 11 constant)
with their callers.

## 2026-10-16 (afternoon): first co-op session on Windows

Two instances on the user's laptop (Intel Arc), one backend: Player 2 joined Player 1's
fireteam from orbit (F10), Player 1 launched Earth patrol (F9), and both loaded into the
Cosmodrome as their Guardians; Player 1's view shows Player 2's nameplate and transmat
arrival. Needed on the way: the test character's appearance (spawn), the client state round
trip (pre-order screen), players known from sign-in (friend lists), configs carrying every
test switch (D1B_* in d1-native.cfg). Both instances ran at 7-20 fps in the world with the
renderer's command recording at 35-125 ms per frame: two games and two renderers sharing
one laptop CPU/GPU. Texture flicker while moving was seen again (renderer, not co-op).

## 2026-10-16 (evening): the Director, unlock flag storage and the server time

The orbit screen is the ship view; the Director opens with the cursor on SET DESTINATION
and Cross (headless: `D1_STATE_PRESS=setup:orbit:h@26+30,j@58+14,x@76`, now matched to the
exact state and with left-stick letters h/j/k/l). For test characters it showed only Earth.
Three things were missing, all on the backend side; with them the Director shows the full
solar system (Earth, Moon, Venus, Mars, Reef, Saturn, Tower, Vanguard, Crucible; dir29).

- **Activity states.** 0x264360(component, list) picks a director activity's state from
  {i8 state, unlock expression} entries scanned from the last: the first true one wins
  (none: 0). 0x58FD40 shows nodes at state 3 and up (4: new). Story missions read
  {2 default} {3: 35xx or 2549} {4: own flag}, many hidden by "0 if NOT 98/435/5998".
  Destinations (0x5909B0) have two more expressions each; the solar-system gates are
  flags 3850, 98, 2539 and 170|2549. `D1_TRACE_DIRECTOR=1` logs the lists.
- **Where flags live.** 0x28E0C0 merges three arrays, first non-zero wins: scopes 9..0
  (0x28BC60 applied 9 down to 0: 7 character stored flags +0x53C0, 5 profile overrides,
  4 profile stored flags +0x383C, 3 profile extra +0x5430, 0 character overrides), scope
  10 (inventory/record derived) and scopes 12/11 (schedule, class grants). The stored
  arrays map slot -> master index through definitions-manager lists (vtable +0x290
  profile 3100, +0x298 profile extra 274, +0x2A0 character 2189), now in
  backend/data/unlock_flag_slots.json. Overrides lose to a stored slot applied later
  (flag 98 is profile slot 57: our all-false profile array reset it). The backend now
  writes each flag setting to its slot and uses the override lists only for flags with
  none. `D1_WATCH_FLAGS=<i>,...` logs which scope writes a flag.
- **Server time.** Scope 12 is a schedule of {flag, state, Unix time} (8476 entries,
  2014-2025: expansion releases, events, weekly rotations) evaluated at 0x265100(context,
  character): the active character's member 9 (0x80801755) member 7 {present, i64 seconds}
  (+0x3E80/+0x3E88), else a context clock that starts at 0. The backend never sent it, so
  the client lived in 1970. It now sends the current time (`D1B_SERVER_TIME` overrides).
  The schedule then sets the expansion flags itself (430/433/434/435/5998) and shows the
  Iron Banner announcement in orbit.

Veteran test characters (`D1B_PROLOGUE_DONE=1`): 836 true, 2838 false, plus 98, 2539,
2549, 2566, 3850, 3916 true.

## 2026-10-16 (night): unlocks, ownership, the Tower, and gear

- **Content ownership.** 623 of 653 activities failed their world-transition purchase
  prerequisites (0x5505C0; D1_DUMP_PREREQS runs it for every activity). The ownership flags
  are profile-extra account flags: 833 (base game; 407 activities test `834 or (833 and not
  830)`), 2668-2670, 5021, 6029. The backend sets them (D1B_OWN_ALL=0 to disable); 3 fail now.
- **Activity permission** (0x2648D0 via 0x547EF0): availability from a provider (*0x26527D8,
  vtable +0x40 -> 0x528C50, answers 7 "unavailable" for e.g. Moon missions) plus two
  requirement lists. The active character's member 15 member 7 (+0x714C) bypasses the lists
  (D1B_ALL_ACTIVITIES); d1-native D1_BYPASS=activities passes the check, shows Director nodes
  in state 2 (locked) as 3, and passes the matchmaking composition check 0xB0C6D0's
  big-party-count-exceeds-teams (settings +0xC4 = 0, source not found) that kept the Tower
  restarting matchmaking. The Tower and Moon missions load.
- **Tower zones.** Walking into a private zone (PRV72.72) starts a z-leg slice-set transition
  (token 2) that precaches and then waits for the host-tabulated region table to carry the
  region with the player's new token. The client reports where it goes in
  client_authoritative_data_update (21), (decoded since: see "moving between zones").
- **Item table.** tools/d1_item_table.py -> backend/data/items.json: client item index = row
  of the inventory item map 80A5FFBE (vtable +0x168/+0x410), names from 80A5FF9C (= the
  client's 0x549570 table) and the string banks 80A5E21A, slot/level/tier at definition
  +0x88..+0x8A, class from the equip flag at +0x164 (Hunter 2488-2492, Titan 2510-2514,
  Warlock 2517-2521; weapon types 2523-2531, 3228, 5001: granted by class, scope 11).
- **Gear.** Equipment slot order (vtable +0x100, 17 rows {bucket hash, slot code @+5}):
  subclass, helmet, gauntlets, chest, legs, class item, primary, special, heavy, ship,
  sparrow, ghost, emblem, shader, emote, horn, artifact. A character's gear lives in: the
  loadout 0x80801855 (peer character member 3, summary member 4; entries in slot order, the
  player configuration 0x912240 reads fixed entries), inventory items 0x80801732 (family 4
  slot 3, id lookup 0x56DC00 by (family, type)), and the active character's member 5
  (20 equipped ids). The can-equip check 0x269A50 (D1_TRACE_EQUIP) failed the weapons on the
  weapon-slot flags 2502-2504 and ship/emblem/shader on 2090/2075/2544; with those set every
  item passes, the character screen shows the full Hunter kit and level 40 (0x80801923
  {f32, i32 level, i16 light} works). Still open: the in-world Guardian is unarmed (Ghost in
  hand), item icons spin (not loaded), light 0 (items carry no stats), sparrow crashes when
  summoned without an instance (0x7420F0; left out of the kit).

## 2026-10-17: the input stack, PC key bindings, key names in button prompts

- **Backfill**: every decompile since 2026-10-14 is now in the repo: 137 more named functions
  in reconstruction/functions.json (plus 24 below, 443 in all) and 1165 unedited decompiles
  in reconstruction/unsorted/decompiled/ (README there: how to reproduce them; Ghidra
  scripts in tools/ghidra/). The graph (uregraph) has the same function nodes.
- **Input globals** 0x1AD40D0 (0xD30 bytes; init 0xACEF0, per-frame 0xACF80, reset
  0xAD160): two 0x3B0-byte pad buffers (index 0x1AD4840) of four 0xC0-byte engine pad
  states (0xAD490), and a **developer keyboard and mouse** block that nothing on the PS4
  fills: keys at 0x1AD4878 + k*4 {u16 held time, u8 down frames} in Bungie's key enum
  (0 Esc, 1-12 F1-F12, 17-26 digits, 31 Q, 32 W, 33 E, 34 R, 45 A, 46 S, 47 D, 57 left
  shift, 68 right shift, 69 left ctrl, 71 left alt, 72 space, 77-80 arrows; 0x69-0x6C = either
  shift / ctrl / win / alt), mouse at 0x1AD4860 {i32 dx, i32 dy, ...} when 0x1AD40D3.
- **input_abstraction_update** 0x926910 for player 0 uses that block while the pad is idle:
  W-S / A-D -> left stick floats (+0x2A0 / +0x2A4), arrows -> look, mouse dx/dy * -pi/1000
  / turn speed -> +0x2A8 / +0x2B0 with +0x280 = 1 (the per-frame "external" look mode), and
  fixed developer keys for the 21 abstract buttons. Abstract button k (0x273EFE0 + k*0x14
  per player 0x300) is engine pad button k: 0 L2, 1 R2 (analog), 2 up, 3 down, 4 left,
  5 right, 6 Options, 7 touch pad, 8 L3, 9 R3, 10 Cross, 11 Circle, 12 Square, 13 Triangle,
  14 L1, 15 R1, 16 touch pad (pad mask table 0x15B5AB0); 17-20 only through remapping.
- **Weapons**: 0xBD5AA0(unit) = current weapon index (0 primary, 1 special, 2 heavy),
  0xBD5340(unit, i) the weapon in slot i, 0xBD7310 the next usable index. The player
  control record's +0x64 / +0x68 (current / desired) cannot select a weapon: 0x91EE90 resets
  them from the unit (0xBD5B80) each update (traced: a write of +0x68 = 1 is gone the next
  update). The weapon keys therefore tap Triangle (primary <-> special) or hold it ~1 s
  (heavy) until 0xBD5AA0 reports the weapon; headless traces show 0 -> 1, 0 -> 2, 2 -> 0,
  0 -> 1, 1 -> 0 (D1_WEAPON_TEST, D1_TRACE_WEAPON).
- **Button prompts**: text is built from localized string parts (0x94AF70 -> 0x8DA890 ->
  0x8DA9D0 per part: a run from 0x8DA760 {+0x30 pool, +0x38 UTF-16 buffer, +0x40 length},
  text decoded by 0x8D5530: UTF-8 (flag +0x1B bit 2) or UTF-16, every unit + the part's
  cipher shift). Button glyphs are private-use characters in parts of their own: Cross
  U+E020 U+E000, Circle E020 E001, Square E020 E002, Triangle E020 E003, touch pad E021
  E005, R2 E006, L2 E007, L1 E008, R1 E009, R3 E010, L3 E012, D-pad up/right/down/left
  E013-E016, Options E017. Button variables ({f2:<hash>} parts, 20 in the English strings)
  resolve through 0x94B0F0: action -> the controller layout's button -> glyph name hash
  (0x2744880.., set by 0x94C350) -> glyph string in tag 0x80AA949E (217 glyph strings,
  12 languages; English 0x80AB0EE2) via 0x8D5220. Charm's decoder keeps only the low byte of
  shifted single-byte characters, which turned these into control characters;
  tools/d1_global_strings_resolve.py now decodes like the game.
- **d1-native**: PC key bindings (Destiny 2 PC defaults, bind_* in d1-native.cfg) become
  DualShock 4 input (held / tapped buttons, stick directions, weapon keys). 0x8D5530 is
  reimplemented (hooks.cpp string_part_decode) and, while the keyboard and mouse were used
  last (prompts = auto), a glyph-only part becomes the bound key's name ("[E]") in a run
  grown from the same pool (0x8D9820; old buffer freed with 0x8DD4C0(&pool, ptr) - passing
  only a {pool, ptr} pair, as Ghidra's signature suggests, corrupts the pool and hangs the
  boot). Headless check: the title screen's Cross prompt becomes "[Space]", interact
  "[E]", the touch pad "[M]"; the game boots and plays as before.
- Not done yet: the menu cursor (Director, character screen) still moves with the left stick
  (WASD); a mouse-driven cursor needs the UI cursor code found.
- **First start on a new account** (user test, 2026-10-17): profile_setup passes the
  brightness screen (step 1 -> 2 by its own "completed" event) but stays at step 3 after
  the screen bounds screen is confirmed: no 0x22 event, a spinner over the background.
  Reproduced headless with controller prompts (not the prompt change). `profile` is now in
  the default bypass list. Correction after test-12/13: the order is 0x16 screen bounds
  (step 1, works), then UI 0x15 (step 3) and 0x17 (step 5), which never come up (spinner)
  on a new account; `profile` now completes only steps 3 and 5, so the screen bounds screen
  is played (`profile_all` completes all three). Why 0x15 / 0x17 never load is open.
- **Prompt regression (test-12)**: removing the backdrop glyph (U+E020/E021) by making its
  run empty drops the whole text: the title's "press to play", the orbit popups and bottom
  bar vanished. Backdrops are now replaced by a space, and key names have no brackets
  (the menu tab hints "[Q]" wrapped in their slots). Rendered checks: title "PRESS SPACE TO
  PLAY", the orbit Iron Banner popup "Space OK". The left-stick glyph (U+E012) shows the move
  keys ("WASD"), the right-stick one (U+E010) "Mouse".
- **Still controller icons**: HUD prompts such as the Ghost's "summon vehicle" /
  "go to orbit" do not go through localized text (no call of 0x748FE0 / 0x745650 outside
  0x94B0F0), so they are icon widgets with fixed images; not replaced yet.
- **Weapon stats / ammo**: item definitions keep their investment stats at +0x130 (one
  0x80801776) +0x30: {u32 stat index, i32 value} (tools/d1_item_table.py -> items.json
  "stats"; weapons carry indices 0, 11-23, 26-28). The loadout's members 13-15 (0x80804703 at
  +0x888/+0x908/+0x988) hold the primary / special / heavy weapon's list; the character data
  copies them to +0x14E0/+0x1560/+0x15E0 (loadout + 0xC58, as the perk lists 9-11 -> +0x1400)
  and 0x910C60 fills the weapon config's 20 stat slots from them. Before, those were zero:
  special and heavy had no ammo (user test). D1_TRACE_GEAR now shows each config's slots
  (Fatebringer 60 90 ... 95, Praedyth's 80 60 ..., Gjallarhorn 40 100 ...).

## 2026-10-17 (afternoon): back to inventory

- **Item lookups** (D1_TRACE_LOOKUP=3, headless, orbit + character screen): the 14 equipped
  items are found in context 4 (profile) by 0x5751AA; the loadout gear cache 0x556C70 also
  looks each one up in contexts 3 (account summary) and 0 (peer view), where there are no
  item objects (it then loads only the item's own resources, 0x5568C0: the item strings tag
  0x54D110 and definitions vtable +0x558, plus the 8 sub-item indices at item +0x26).
- **Resources** (D1_TRACE_RESOURCES=1, 0x349C10 reimplemented: 0xE2280 on the loaded set
  0x2693C10): opening the character screen loads the kit's definitions (0x25B07E) and item
  strings tags (0x54B220); all of them load. So the slot spinners are not definitions or
  strings: the item strings tag +0x60 is the icon record (e.g. 0x80A59CBE in
  investment_globals: {name hash, two texture tags, ...}), loaded by the UI's own path.
- **Item object 0x80801732** members: 0 id, 1 {owner, location: 2 bits, bias 1 (-1..2)},
  2 {i32, i32, i16}, 3 item index, 4 eight sub-item indices (i16), 5 instance data
  0x80801846 {0x8080176b {i32, i32, i32, i16}, 5 x {...}, i16, 36 bytes, 8 bytes, u8},
  6 eight i16, 7 eight i32. Every member has a presence bit; absent = client default.
- **Active character member 8** (+0x3660, 0x808047A7): {u7 count, up to 127 x 0x8080176b}
  - the list 0x273E40/0x273EF0 iterates (entries with an item index at +0xC); 0x551400 reads
  it with the item table 0x54C020. Probably stackables (materials, consumables).
- The backend now also sends a backpack of unequipped items (D1B_BACKPACK, default a set
  of exotic weapons) as item objects owned by the character, and the sparrow again
  (D1B_NO_SPARROW=1 leaves it out): the user's test showed "no vehicles available" because
  the kit had none. The headless Ghost-menu summon (touch pad + Square) did not reach
  0x7420F0, so the old crash is not re-checked yet.
- **The character's inventory list**: active character member 3 (+0x30, 0x80800F9F) is
  {i32 count, 340 x 0x808016E0 {i16 item index, i64 instance id, i32, i32, i32}}. The world
  tag loader (fillers at vtable 0x193EB40 etc.: peer view 0x576070 -> 0x556C70 on the
  summary's loadout; character instance 0x576410 -> 0x554B90) walks it from +0x38 and loads
  each item's gear (0x5551A0 with the definition's +0x58 index; equipped ones checked
  against the equipment by 0x269750). The backend never sent it: the game had item objects
  and an equipment list but no items "in" the character. It now lists the equipped and
  backpack items (D1B_NO_INVENTORY=1 leaves it out). User test-15: the sparrow spawns and
  can be ridden; the sniper has a magazine (4) from the weapon stats; the weapon in hand,
  the item icons and the inventory tab were still missing.
- **Fast rendered checks**: D1_NG_EVERY=100000 D1_NG_EVERY_WORLD=<s> D1_NG_EVERY_STATE=
  setup:orbit draws nothing until orbit, which then renders after ~2.5 min instead of
  ~11 min. Attached in the world the first frames stay black (llvmpipe at 0.5 fps).

## 2026-10-17 (afternoon): seeing the world here; the invisible weapon

- **Rendered checks in the world** without the user: a fresh test character, orbit,
  `D1_LAUNCH_ACTIVITY=93` (Earth patrol), nothing drawn until 45 s into the world
  (`D1_NG_EVERY=100000 D1_NG_EVERY_WORLD=45`), then drawing at a 640x360 internal resolution
  with frames and render targets dumped (`D1_NG_FRAMES`, `D1_NG_DUMP_EVERY`, `D1_NG_SNAP`,
  `D1_NG_TARGETS`): about 8 minutes from start to an in-world frame on llvmpipe. (Earlier
  attempts showed black frames because the X screenshot was taken, not the frame; auto
  exposure also needs ~40 s of world time.) User test-16 reproduced: HUD Fatebringer 10/44,
  special 6, heavy 0, hands in the holding pose, no weapon.
- **Not drawn at all**: the frame's depth targets contain the hands but no weapon, so the
  game submits no weapon draws (not a shading problem).
- **Weapon gear** (D1_TRACE_GEARCACHE): the weapon gear cache (registry *0x26BEA80, made by
  0x63F0E0 with the player/ship/ghost/vehicle registries) gets one request per weapon from
  0x914A80 (0x672B60 builds the description from the weapon config) via 0x63FB20 ->
  0x63BB10. Entry states (0x639D30 / 0x639E00): 1 load the tags, 2-5 build, 6 done, 7
  failed; all three weapons reach 6. Their descriptions were all -1: a loadout entry's
  member 6 (0x808046BC, 6 x {i8 key, i16 index}) holds the item's gear parts, which the
  weapon config (0x9109B0) looks up for keys 5-7 in the investment gear table (0x54C6B0:
  investment globals +0x320). Those parts are the definition arrangement's second list
  (+0x20, class 0x8080101C: weapons keys 5/6, armor 0/1/2) - and they are **dyes**
  (gear tags 0x80801AF4 such as content\sandbox\shared\weapon_dyes\weapon_slot_0_raid_1
  .gear_dye). The backend now sends them (items.json "gear"); the requests carry the dye
  tags, but the weapon is still not drawn. The weapon's art comes from the sandbox pattern
  row (weapon config +0: gear 0x80A6A02E etc., type 0x80800734, ~20 KB, in
  investment_assets) and is loaded too. Solved below.

## 2026-10-17 (evening): weapon, armour and ship models (loadout base gear)

- **Cause**: loadout entry member 3 (0x8080183C @+0xC, i16) is the item's **base gear
  index** into the gear base table 0x54C5B0 (the definition arrangement's base, items.json
  `base`: Fatebringer 1378). The backend sent 0. 0x54DFF0 (player record build) resolves each
  slot's base with 0x54F840 (base entry part hashes, gender variants @+4, override indices
  from member 4 @+0xE, 7 x i16; 0x58EA60 hash -> tag) into up to eight part tags at player
  record +0x9C8 + slot * 0x20. With 0 the weapons had no parts at all and the armour got a
  stand-in (0x809F837E in every body slot).
- **The path to the screen**: the player configuration (0x912240) copies the slot's parts
  into each weapon configuration (0x910C60 -> 0x9109B0: +0x24, plus dyes from member 6 keys
  5-7); 0x669B20 builds the weapon object's gear description (0x672B60) and sets its weapon
  gear component (0x644640). Gear components (registry 0x26BEAB0: 0 player 0x641BB0, 1 weapon
  0x6440E0, 2 ship 0x642A30) update through 0x63D0E0 / 0x63D290 and install each part with
  0x63EA00, which spawns the part's child object (0x308EB0) - the visible model. Traced with
  `D1_TRACE_CALLS=63ea00:80,9109b0:12/1+20`: before, all weapon slots were -1; after, each
  weapon has 5-6 parts (Fatebringer 80a743a4 80a73ba9 ...), the body five Iron Banner pieces
  and the ship six parts (80a7bd65 ...).
- **Verified rendered** (wrun.sh, Earth patrol): Fatebringer drawn in the hand, real
  gauntlets on the arms.
- The weapon gear cache (0x63FB20) only carries the dyes (build type 1: done once the tags
  load); it gates loading (0x9141F0), it is not the model.
- **New research tool**: `D1_TRACE_CALLS=off[:n][/arg[+bytes]],...` logs the first n calls of
  up to 16 eboot functions (six integer arguments, return value, caller) and can dump the
  memory an argument points at. A gdb watchpoint (Python breakpoint classes, armed from a
  breakpoint on `d1::install_game_hooks` once the eboot is mapped) found 0x54F840.

## 2026-10-17 (night): frame timing, CPU use, aim, scene resolution, level / grimoire

- **Slow motion above 30 fps**: the game-time update (0x591710) runs elapsed / period ticks
  but caps the count per frame (about two: min(0xB9F400, 2 x time scale, ...)), keeping the
  remainder only when not capped. With `fps = 120` (8.3 ms period) a 20-25 ms frame lost
  time. The game_time_hook now runs in both modes: one tick of the frame's real length
  (1-33.4 ms), then (capped mode) the period goes back to 1/N for the limiter's wait.
- **CPU**: perf on the headless build (Linux, `perf record -g`, scratch tooling): 29% of
  samples were context switches from sceKernelWaitSema / SignalSema (notify_all woke every
  waiter per unit) and 11% the wake-ups themselves. Semaphores now notify one waiter per
  unit unless a waiter wants more than one (context switches 29% -> 17%). Implemented
  imports now jump straight to their code (the logging entry with two shared atomic
  counters ran on every call; D1_CALL_STATS=1 keeps it). Windows sleep_us spun out every
  sleep under 0.6 ms and the last 0.5 ms of longer ones; it now waits on a high-resolution
  timer (long sleeps spin only their last 0.3 ms). Import counts in the world (headless,
  per frame): ~150 semaphore waits and signals, 1560 sceGnmIsUserPaEnabled, 10 yields.
- **Mouse buttons**: Mouse2 was SDL button 2 (middle); Mouse1-5 now map to left, right,
  middle, X1, X2. `aim = toggle` (settings) makes the aim action a toggle.
- **3D scene resolution**: 0x7ED1C0 returns the scene size from globals 0x18DCC58 /
  0x18DCC5C (u16 1920, 1080) clamped to 320..1920 x 240..1080; the world's render targets
  follow it, so `render_resolution` only resized display buffers and UI. Patched (globals
  and clamp immediates at 0x7ED1DA / 0x7ED200): 960x540 renders a correct world at 960x540
  (wrun.sh). Above 1920x1080 the game crashes in a job at the title screen (eboot+0xFF000,
  job pointer 0x19C2F) - some per-frame buffer is sized for 1080p; the scene is capped at
  1920x1080 until that is found. (Found 2026-12-25, B0281: it was the game stopping itself, its table of target slots and
  the 15 MB for a frame's targets being sized for that screen. P0145.)
- **Level, Light, grimoire**: 0x80801923 {f32, i32, i16} is not {progress, level, light}:
  checked on screen with distinct values, it is the nameplate's progress bar towards the
  next level, the **grimoire score** (the stacked-cards number on the character screen) and
  an index the game fills itself. The character level comes from the level progression
  (definitions globals +0x166 = 117; scope 1 = active character member 8, 0x8080176B
  {i32 total xp, i32, i32, i16 progression}); its 40 steps need 0, 900, 4100, 5000, 6000,
  7000, 8000, 30 x 9000, 10000, 15000, 20000 xp (346000 for 40; 0x274AF0 walks them,
  0x266520 / 0x265C50 recompute active character member 17 from it). The backend sends the
  progression now; the screens still show level 0 (the value they read is not found yet).
  Light is computed (0x2661E0) from the equipped items' stat 0 (definitions globals +0x140),
  each item's value coming from its talent grid (instance data member 2, i16 @+0x20 ->
  definitions vtable +0x4E0), the grid nodes' step states and the quality bytes
  (instance +0x46 / +0x7E, 0x286CE0 interpolates min..max); items carry no instance data
  yet, so Light is 0. Instance member 0 (0x8080176B) is the item's own progression (scope 2),
  not a primary stat.
- New research switches: D1_TRACE_LEVEL (level progression steps, talent grid probes),
  D1_DUMP_MEM (write memory at a global pointer chain to a file at a time in a state),
  D1_FIND_MEM (find a byte pattern in guest memory).

## 2026-10-17 (late): game time internals, renderer costs on a real GPU, the native device layer

Game time (0x591D40 -> 0x591710, per frame):
- Frame timestamps come from the TSC (sceKernelReadTsc / sceKernelGetTscFrequency, scale
  stored by time_control init 0x593F00 at time_control_globals (0x26BCD18) +0x28 as
  ticks per microsecond); 0x594460 (frame begin / limiter) waits until the last frame + the
  period (time_control_config 0x26BCD08 +8, us) and passes the frame's microseconds on.
- 0x591710(elapsed, &dt, &ticks, &dt2, &ticks2): in the fixed-tick mode (0x18DCAA4 set and
  game speed 1) every frame is one tick of the nominal length (game time globals 0x26BC880
  +8, seconds; +4 integer ticks per second; 0x591B80 / 0x591BF0 return them). The tick's dt
  is that nominal, not the elapsed time - the whole simulation steps by it.
- 0x591C80 (230 callers) converts seconds to ticks with the current integer rate; 0x591BA0
  advances the tick counter (game time globals 2 +0xC).
- The orbit character screen lost its character whenever the nominal was not exactly
  1 / integer rate (29 ticks a second at 33.366 ms): the hook now sets both as a consistent
  pair before the call. Scoping the real tick to the player update alone does not work:
  the kick curves (0x8FFD80, from the frame driver 0x74D110) and everything else step by the
  nominal too, so it has to follow the frame globally.
- Here (Linux) game time = real time at 30 and 144 fps and walking 3 s covers the same
  distance at both (player position: player globals 0x273EB28 +0x90). The user still sees a
  sped-up game on Windows; a 10 s "timing:" summary (real / measured / game seconds) was
  added to find out where.

Renderer cost on the user's RTX 5090 (test-19, Earth patrol, ~3,900 draws a frame): the
converting renderer's thread spends ~10.4 ms a frame (commands 3.6, pipeline lookup 2.5,
descriptors 1.25, geometry 1-3, pre-pass 1.3); the game's frame is 13-19 ms. Stutter came
from a texture mip check that read the staging copy back from write-combined video memory
(5-9 ms) - fixed - and from first-time pipeline creation. The null GPU still parses ~68k
PM4 packets per flip next to the native renderer. Job threads (4 + 4) poll lock-free
queues (0xFA750, mfence loop) and wait on semaphores: most of the CPU use.

Decision: replace the conversion of PM4 command buffers with a native Vulkan implementation
of Bungie's GPU device layer (0x7DB000-0x7E6000, calling Gnmx at 0xF88000-0xF90000 and the
Gnm builders at 0xF7C000-0xF88000). Mapping in progress.

## 2026-12-07: the stored character in the prologue

- A fresh account with the stored model (docs/backend-accounts.md; `D1B_TEST_CHARACTER=1`, a Hunter with
  only Gunslinger equipped, level record 117 at total 0, flag 2838) goes signin -> prologue (activity 164,
  `act_cosmo_m0_highway`, scenario checksum 0x8FE07299 from the package table) -> `activity:in_world`.
  Frames: the transmat, then first person with the radar and the Ghost; no weapon, as a new character
  has none before the mission gives one. Build 811668e, headless, llvmpipe at about 1.5 fps in the world.
- On llvmpipe the game's own hitch watchdog (BLOCK_DETECT, 0x92A3D0: "hitch detected ... world
  controller state ...") ended the first run with an illegal instruction in its crash routine
  (0x9489D0 -> 0xB407A0) about a minute into the world; `D1_NO_BLOCK_DETECT=1` is needed for software
  rendering.
- Activity host client messages the backend leaves unanswered in the prologue: 15 (keepalive),
  17 (state refresh request), 28 (entity-slot authority), 36 (membership acknowledgement, 4 bytes),
  37 (heartbeat, 1,320 bytes). None of them stops the spawn. The mission itself (resurrection,
  objectives, the first weapon) is the host's script (`script_state` / `script_event`, 38/39), which
  the backend does not run yet.

## 2026-12-07: where the prologue starts

The stored character entered the prologue at night on the `array` bubble. On retail it starts on the highway
among the abandoned cars. The cause is the instance message the backend sent.

- **Names are FNV-1 hashes** (32-bit, basis `811c9dc5`, multiply then xor; `811c9dc5` is ""):
  `act_cosmo_m0_highway` = `992bb471`, `story` = `648999f4` (the definition's `+0xa4`, earlier called the
  matchmaking content hash), `default` = `2ea8fb98` (the default spawn group, `026adbf8`).
- **The spawn path.** `player_spawning_update` (`00412800`) reads the activity-mode client reference (type
  0x10). Its `+0x674` is a slice set and `+0x678` a spawn group, used while that slice set is current. Otherwise
  it uses the player definition's `+0x580`; "" means the four default strategies at `01936ff0`. In our runs the
  one type-0x10 reference has slice set -1 and group "" (the host filled them on retail). The spawn registry
  (`*0x25d7678`) lists the spawn-point tags of the loaded slice sets: class `80800701`, count at `+8`, 0x30-byte
  points from `+0x30` (rotation, position `+0x10`, group hash `+0x20`).
- **Regions.** A scenario client's bubbles are sorted by name (prologue: 22, `array` 0 … `highway` 14 …). A
  region is `bubble * 8 + slice set`. The client's earlier `PRV72.72` was `dome_c`'s base set.
- **The instance message** (HOST_INSTANCE 1, type `80800e76` -> `80800b8f`) carries the start region at `@0x54`
  and a spawn hash at `@0x58` (`0077fbf0` -> `0077fd50`, kept at the transition's `+0x130`/`+0x134`, passed to
  `0033cc80`). The membership's region table must list that region with the player. The per-bubble array
  (`@0x14`) takes 0 or 1 only: the client rejects anything larger ("activity client bubble state > 1 chosen").
- **Result.** Region 113 (the intro phase's set, highway set 1): the client changes to it (`PRV113.1`) but finds
  no spawn points and stays black. That set is where the host's resurrection cinematic (`pf_104_res`) runs.
  Region 112 (highway set 0): the player spawns among the cars by the Cosmodrome wall, in daylight.
- **Now.** `activity_table.py` derives `start_region` from the first phase (prologue 112; 33 activities have
  one) and the backend sends it for a private instance. The cinematic, the objectives and the first weapon still
  need the host's mission script.
- `D1_TRACE_REFS` (native, research) now also logs the type-0x10 references' slice set and spawn group, the
  current slice set, and the spawn registry's tags and points.

## 2026-12-07: moving between zones (client authoritative data)

In Cosmodrome patrol (`patrol_deltas_com01`) the player spawned at (-634, -559, 63), inside the private set
`PRV64.64`. The client began a z-leg to that set (token 2) and waited for the host-tabulated region table to list
region 64 with token 2 in its slot (`00778d60`: the entry's region equals the target and its token at the local
peer index equals the transition token). The backend always listed only the start region with token 1, so the
move never completed and the player stood still (reported from the owner's PC; reproduced headless).

- **Type 21 decoded.** `client_authoritative_data_update` is one "present" bit, then 0x80800C56 {properties
  0x80800B1F, slice sets 0x80800D9F, ..}. Each member has its own "present" bit and is sent only when it
  changed: that is the "delta" encoding. 0x80800D9F is {0x80800D82 current, 0x80800D82 transition target, u8
  transition token, u8, i3}; 0x80800D82 is {i10 region (-1 none), u32, i32, i2, i2, u8, region report
  0x80800B18}. The target is the region of a transition under way; when it completes it becomes the current one
  and the target is -1. Captured in patrol: the initial transition (target 0, token 1), its completion (current 0
  with the ambassador's region session, target -1), then the z-leg (target 64, token 2). Every activity client
  of a machine sends the same data.
- **The backend** keeps each connection's slots and token and builds the table from them: one entry per region
  a player is in or going to, each slot's token there (0 where it is not), the start region with token 1 for a
  player who has not reported yet. The public region's session goes only in that region's entry. A change
  pushes membership.
- **Result.** The client now accepts region 64 ("PAH tabulated data now includes us", "PAH assigned
  ambassadorship to us") and precaches the private set. It does not switch while the player stands at the
  patrol spawn, and that is the game's own rule, not a missing message: for a z-leg (transition type 3) the
  phase is not timed. `0077f480` walks the activation volumes the player's unit is in (iterator `00307f80`,
  per-unit list at `*0x2689648`): every volume has a bubble (+0xe), a kind (`00308260`) and a distance
  (`00308220`), and the manager keeps the nearest one at +0x36c (bubble), +0x374 (volume), +0x378 (distance)
  and a smoothed distance at +0x380. The smoothed distance against three thresholds (`001ec2f0`, `001ec320`,
  `001ec350`, scaled by `001ec380`) gives phase 1, 2 or 3. Phase 4 (the switch, with +0x390 "held" set) needs
  the unit in volumes of one bubble only, at least one of kind 2 and none of kind 1 or 4, and the unit's
  "inside one bubble" bit (`00306870`, set by `00306a90`). At the Steppes patrol spawn (about -634, -560, 63)
  the player is in bubble 17, volume 372, distance 32, phase 3; walking out into the open gives volume 350,
  distance 47, phase 2; walking back into the building behind the spawn gives volume 370, distance 18, then
  volume 335, distance 29 at its back wall.
- **Not verified.** The switch itself (phase 4, the "slice-set-switch task" for PRV64.64, the private set
  instantiated) has not been seen: the headless test could not steer the character through the building to a
  kind 2 volume (about one frame a second on software rendering, and the same scripted walk sometimes stops at
  the spawn). It needs a played run that walks from the patrol spawn into the neighbouring area.
- `D1_TRACE_SLICE=1` (native, research) logs the slice-set transition manager (`*0x26ca098`) whenever the state
  its switch decision (`00780e60`) reads changes: transition type, task bits, current and target region, phase,
  token, the host-tabulated entry, the target's load status, the target group instance status, and the z-leg
  bubble, volume and distance. `D1_STATE_PRESS` takes `Y@<secs>+<yaw>` (turn until the player faces that yaw)
  for headless walks.

## 2026-12-09: how missions reach the client (sensor rows), and other D1 projects

Read the other Destiny 1 PC projects against our open question on host-spawned entities. Details
and addresses: [activity-host-sensors.md](activity-host-sensors.md); the projects, licences and
which copies we hold: [related-projects.md](related-projects.md).

- The activity host never replicates entities. Mission state goes down as sensor rows in host
  message 5 `sensor_auth_update` (queue element 0x13 -> frame decoder 0x2A1C40 -> walker
  0x2D0CD0), and the physics host spawns AI to match. Kills and triggers come back in message 6.
  This is Bungie's own model (GDC 2015) and what D1 Reimagined serves on our exact executable.
- A row is named by our client reference id {group key, kind, index}. The unbound phases and
  script objects are host-only and are expected to stay unbound.
- The Demonware/replication stack is for console-to-console co-op, not for the activity host.
- Not yet verified in d1-native. Next: the row table in backend/src/ah.rs, lifetime and cinematic
  rows for the prologue's revive.

## 2026-12-09: message 5 in the backend (lifetime only), from our own pseudocode

- Read the message 5 path in our analysis: frame header in `0x2A1C40` (u8 gen, authority bit with
  65 bits + object, u32 stamp), walker `0x2D0CD0` (init bit; per entry present bit, 55-bit name,
  u32 bit length of the rest, A: fresh bit + image, B: has_b, flag, fresh, image, u32 revision).
  Row images: present bit, then `0x2C8340` -> `0x101EB30`, the descriptor reader the investment
  codec already mirrors. Bit helpers `0x73430` (1 bit), `0x72C70` (n bits), `0x732B0` (skip n
  bits) are MSB-first; `0x732A0` only returns the bit position.
- Sense writer `0x2D0640`: initial bit (`!+0x62B`), u8 gen (`+0x618`), reserved bit, entries with
  B images delta-encoded against the last sent (`0x2C9D20`, change test `0x2C9E20`).
- `backend/src/sensor.rs` sends the prologue's rows (lifetime pregame -> active); the derived row
  list matches the client's own 24-row list for slice set 113. Not yet run with the game.

## 2026-12-10: message 5 against the running game (lavapipe, this repo's runtime)

Run in a cloud workspace: d1-native (Linux, `D1_WINDOW=0`, lavapipe), the backend, a fresh test
character, `D1_AUTOPRESS=3`, `D1_NO_BLOCK_DETECT=1` (software frames take ~0.5 s and trip the
BLOCK_DETECT hitch watchdog, thread 0x92A3D0, which halts the game: the first run's "crash"),
`D1_FORCE_LIFETIME=1` (the stand-in reports pregame, so only the backend can make it active).
The prologue reaches activity:in_world in about 3 minutes.

- **The client takes message 5.** The walker 0x2D0CD0 runs on every frame (gen 0 is right).
- **Rows are bound at physics_join.** The name lookup (0x2CEC30 -> 0x1071D0) fails for every
  frame before it and succeeds after. The client's first sense (message 6, initial) arrives at
  the same instant as `activity:physics_join`, its second at `activity:in_world`. The backend now
  sends the full list again at the first sense.
- **Every declared row must be named.** The end-of-frame step runs only when no row is pending
  (0x2D1600). A fresh entry with the image absent and no B clears a row's pending flag without
  its layout; with all 24 rows sent this way 0x2D1600 returns true.
- **The authority grant is taken.** Table 0x80800CF7 (u32, 65 x 0x80800B83 {u8[8] machine,
  u16 seq, bool applied}); the live hosts' join grant is blocks 0..bubbles-1 and 64 to the
  client's machine id, seq 1, not applied. 0x2A1AB0 runs for each granted block.
- **The lifetime value is decoded but not applied yet.** 0x2C9AE0 decodes the 0x808008A3 image
  (true) on every frame; the setter in this build is **0x11DE50** (method table entry at
  0x1917038, class table 0x1916FF0; memcpy of 0x504 bytes to +0x1AC), reached through
  0x2D2F30 -> 0x2CED30 -> 0x353420. 0x2D2F30 is never entered: the walker's apply loop over its
  three client pools finds no row there. Open: what fills those pools.
- The reference manager files the activity bundle's 21 references under 0x3C2F5ED5 (group 2)
  and leaves group 0x4786C0E0 empty, while the client's own sense names its rows 0x4786C0E0
  (as on 2026-10-15). Lookups of 0x4786C0E0 succeed after physics_join regardless.

## 2026-12-10: the activity host against the live host (start regions, region records)

Compared `backend/src/ah.rs` with what D1 Reimagined's notes report from live-server captures. The full table of
differences is in [activity-host-sensors.md](activity-host-sensors.md), "Where our host differs from the live host".

- **Start regions.** The live host started story missions in the slice set named after the first phase (the
  prologue: 113), one above the base set we had derived. All 24 activities with a package-derived start and a
  captured one agree, so `activities.tsv` now gives the phase set itself, the scenario's public regions (slice-set
  entry `+0x0c`) and the captured start. Patrols and the Tower have no phases and take the capture: the Cosmodrome
  patrol starts in public region 56, not 0.
- **Verified in the game (headless, activity 93).** The player now spawns in the Steppes in daylight, at about
  (47, -739, 12), where before it stood by a building at night at (-634, -560, 63) in region 0. With no input the
  client starts a z-leg to `PUB48.48` about 20 s later, as D1 Reimagined saw in its lab and in the live capture, and
  starts a second public instance for it.
- **Bug found by that run.** The second public instance was linked to the first public instance instead of the
  mission host, so the mission host never advertised its host id for region 48. Fixed (`mission_host_of`).
- **The highway start of the prologue is a stand-in.** Region 112 was chosen because 113 has no spawn points. The
  live host started in 113 and placed the player with the resurrection cinematic's sensor row. `Scenario::
  mission_start` keeps the base set until those rows exist.

## 2026-12-10: characters served from real account data (Bungie.net import, character choice)

Details: [backend-accounts.md](backend-accounts.md).

- **Import.** `d1-backend import-bungie` turns a Bungie.net account (Dattowatto's, in
  `analysis/research/bungie-accounts`) into a stored account: three characters with their appearance, 34 character
  records each and 4 account records, their 17 equipped items each, stats and grimoire score. Nothing is made up;
  what the public API does not give (backpack, vault, currencies) is not there.
- **Appearance.** Bungie.net's customization hashes are the entries of two hash lists of the investment
  definitions, and the client's appearance holds their positions. A customization option table (root `+0xf8`) lists
  what each race and gender can take. A screen-made creation request is reproduced bit for bit from its hashes.
- **Choosing a character is 0x1F8 {character id}.** The backend used to make the last character active on its own,
  so the character screen never asked. Now none is active after sign-in.
- **The character screen's level and Light.** Level is the summary loadout's member 0 (checked with a distinct
  value: 15 showed). Light is row 0 of the loadout's member 12, the character's stat list. Both were unset before,
  which is why the list showed 0 for every character.
- **Item instance record.** Instance data member 0 is the item's own progression record. The backend sent
  {stat index, value, value} there, against what 2026-10-17 had already found; it now sends the record.
- **Seen in the game (headless).** The character screen lists Titan / Exo Male, Warlock / Awoken Female, Hunter /
  Human Female at level 40 and Light 400 with their emblems and the Titan in his armour. Choosing the Warlock
  loaded the Cosmodrome patrol with her hand cannon in hand and special and heavy in the HUD.
- **Gone.** `D1B_TEST_CHARACTER`, `D1B_PROLOGUE_DONE`. Headless runs use an imported account or
  `d1-backend new-character`.
- **Open.** Item instance data (talent grids, rolls), so the client's own per-item stats are 0. Activity
  completions, so `D1B_ALL_ACTIVITIES=1` is still needed to list every activity.
- **Perk lists (added the same day).** The loadout's perk lists (members 8 to 11) are rows of the investment perk
  table; the client maps a row to a sandbox perk through a table of the sandbox definitions root with the same
  1058 rows. They are now filled from the active perks Bungie.net reported for the equipped items. `D1_TRACE_LEVEL`
  also logs the level and Light the client computes (40 and 400 for the imported characters).
- **Item level, quality and talent grid (added the same day).** Inventory item member 2 is `{i32 level, i32,
  i16 quality}`, not a quantity: `00281a20` computes attack and defense from the stat's curve at level +
  quality / 10 (level 60 is 400, which is what Bungie.net shows for its level 60 items). An item's talent grid
  is the i16 behind definition `+0x58`, a row of the grid list at root `+0x468`. `talent_grids.tsv` is generated
  from the 1,225 grid tags, and the instance data now carries the grid row, node bytes and roll bytes built from
  Bungie.net's node states. Details: [investment.md](investment.md), "Talent grids". Seen in the game: the
  client's own total over the imported character's equipment is Light 400 (each weapon and armour piece 400,
  two of them from level 50 and quality 100), where every item gave 0 before.
- **A test race, fixed.** Two backend tests each reset the one account store; the new code only changed their
  timing. Tests that use the store now hold `account::test_store()`.
- **Patrol crash since 273f2a1 (sensor rows, not this work).** A few seconds after `activity:in_world` in the
  Cosmodrome patrol the client's row walker (`0x2D0CD0`, first decode at `0x2d0f2a`) decodes a row's A image with
  a null type descriptor (`0x101eb6b`, fault address 0x18). Last backend line both times: `sensor: lifetime
  .../16/180 -> 3`. Reproduces without the perk lists; the evidence went to the session working on the sensors.
  `D1_TRACE_ROWTYPES=1` (new) logs each type the update decoder is asked for: the walker decodes 17 row types
  with a descriptor, the lifetime type among them, then a row whose type handle is 0.
- **Stat rolls (2026-12-10).** `talent_grids.tsv` now carries each variant's stat entries and level bonus, and
  the backend computes an instance's stats the way `0026fa00` does (`item_stats.rs`). Intellect, Discipline and
  Strength are split over the armour slots by weights in the stat's curves (9 : 8 : 12 : 11 : 5 : 5 : 10 of
  516 at level 60). The roll bytes sent are the ones that give Bungie.net's numbers: all 21 such items of the
  saved account match exactly.
- **Equipped items that the client refused.** The artifact, emblem and emote failed the can-equip check: the
  artifact slot's unlock (4998) and the items' own requirement flags (2120, 3263) were false. The import now
  sets the flags an equipped item's slot and requirement expressions name (`items.tsv` has the expressions as
  `requirements`; the slot list is root `+0x1b8`). Seen in the game: all 17 items pass, and the client's own
  totals are Intellect 213, Discipline 314, Strength 198 for the Hunter, as on Bungie.net (the Warlock's were
  79 / 286 / 222 against 79 / 323 / 303 before, short by exactly her artifact).
- **The definitions manager's vtable** is at `0190cf40`; a slot's function names the list it reads by the
  root offset (e.g. `+0x100` reads root `+0x1b8`, `+0x290` to `+0x2a0` read `+0x528`).
- **Activity completions (2026-12-10).** Bungie's manifest names each activity's completion flag by hash, and
  the client's flag storage maps the hash to a character flag index (all 564). The import sets the flags of the
  activities `activities.json` marks completed. The Director's nodes are the destination tags named by root
  `+0x38` (docs/investment.md, "The Director's nodes"); with the completions, the Warlock's Director has 94
  hidden, 4 locked, 27 state-3 and 127 state-4 nodes (was 106 / 17 / 60 / 69). 3850, in the hard-coded
  veteran flags, is The Dreadnaught's completion flag and comes from the data now, and so do the weapon slot flags; the default
  ship, emblem and shader flags (2090, 2075, 2544) belonged to the invented kit and are gone. The Cosmodrome patrol launches without `D1B_ALL_ACTIVITIES`. The Warlock's
  own Intellect, Discipline and Strength over her equipment are 79 / 323 / 303, as on Bungie.net.
- **Every unlock flag scope (0x28BC60) and which hard-coded flags the client derives.** Scopes, merged first
  non-zero wins (0x28E0C0): 0 character overrides (+0x7054 flags, +0x70a8 counters); 1 the caller's list
  (+0x3c); 2 the current activity (+0x2c22/+0x2c24 through the manager's +0x328); 3 profile extra stored;
  4 profile stored (0028c860); 5 profile overrides (+0x4ac8 flags, +0x4bcc counters: the backend's); 6 profile
  counters (+0x4dd0); 7 character stored flags (+0x53c0) and counters; 8 progression records (0028cec0: a
  completed step's flag, profile 00273d30, character 00273e40); 9 timers (+0x6dc0 against the time); 10 items
  (0028cbf0: bucket-has-item flags, then each item's definition); 11 class (002664c0); 12 the schedule at the
  server time (00265100). With an imported account and none of the backend's veteran flags
  (`D1_WATCH_FLAGS`), 2539, 2549 and 2566 come out true by scope 8, 98 false by scope 4 and 3916 unset; the
  veteran list is now 98 and 3916. Bungie's public inventory has empty quest and bounty buckets, so the
  quest-step flags the Director also tests (e.g. 3526, 3532, 3601, 3137: 154 of the flags its expressions
  name have no stored slot) cannot be imported.

- **Rewards: what the backend can pay and how it gets there (2026-12-10).** Three investment messages carry an
  incident to the world server (`0x130`, `0x131`, `0x4c2`); headless patrols with emotes and the trigger held sent
  none, only one activity-host incident (message 18) per run. An activity's incident reward entries are another
  stripped table (root `+0x3c8`, read through definitions manager `+0x4a8` by `0027a430`). Grant category 114 is
  combat experience (level, prestige, display xp, base item level, the listed items' weapon, armour, ghost and
  subclass progressions). `backend/src/rewards.rs` applies it with the release schedule (root `+0x518`) at the
  server time; the level policies cap at 40 / 34 / 7 by 435, 5021 and 2668 and hold a character at level 2 while
  character flag 2867 is false (unknown what sets it). In game (`D1B_TEST_XP=2500`, the Warlock's level record
  set to 1,000 xp, `D1B_FLAGS_TRUE=2867`, orbit): the backend's grant took her from level 2 to 3 and the client's
  stored level followed after the profile push (`D1_TRACE_LEVEL`). The client reports its character state about
  twice in 15 minutes in orbit, so that is how often the research switch pays. `D1_STATE_PRESS` takes several
  state scripts separated by `;` (character screen, then the world).
- Talent grid material choice (instance `+0x4e`, member 5). `00285190` takes a step's requirement set from the
  u16 list at the client's step `+0x10` (tool step `+0x20`): the only one, or the one `+0x4e` names. `00283b20`
  sets `+0x4e` at random below grid byte `+0x32`. The sets are root `+0x458` rows (12-byte entries `{u16 item
  row, u16, i32 count, u16 flags}`). Bungie.net's step index of a one-step node is a variant, so every variant
  of Ascendant Shell's nodes shares step 0's list. talent_grids.tsv gains `choices` and `costs`; the import
  reads the item pages' `materialsToUpgrade` and serves the choice that costs the same: the saved account's two
  shells want Relic Iron, choice 1.
- Talent grid requests 0x321 / 0x322 / 0x324 come from the item screens (`00a43860`): activate, swap within an
  exclusive set (node `+0x38`), activate with another item. They were answered and ignored. The backend now
  applies 0x321 and 0x322 (inferred from the client's checks `00284e10`, `00286130`; the server's own code is
  not in the client), keeps the rolls, swaps the simulated perks the change touches and pushes the profile
  (bap.rs pushed only after client state reports). In game, `D1_TEST_GRID` sent 0x322 through the client's own
  sender `005530e0`: the Hunter's Discipline / Strength over the equipment went 314 / 198 -> 337 / 175, as the
  backend computes. An earlier run picked the Hunter rather than the Warlock at the character screen, and the
  backend refused the Warlock's item, as it should.
- A variant's perks (variant `+0x20`) match Bungie.net's perk list for 24 of 48 items; the rest list more.

## 2026-12-10: the backend's rows spawn the player in A Guardian Rises

Same bench as above (d1-native on Linux, `D1_WINDOW=0`, lavapipe, `D1_AUTOPRESS=3`,
`D1_NO_BLOCK_DETECT=1`), with `D1B_TEST_CHARACTER=1` (the headless bench cannot drive the
creation screens: the cursor-based menus need a pointer on a card, and stick pushes move it a
frame-rate-dependent distance) and `D1B_SENSOR_CLIENTS` holding the client's own 99-row pool for
slice set 113 (from `D1_TRACE_PENDING_ALL`). `D1_TRACE_SPAWN` logs the gate every 10 s.

| run | lifetime image | native stand-ins | gate (0x415700) | unit |
|---|---|---|---|---|
| A | state only, rest zero | task 9, fireteam publish | open after lifetime 3 | **-1 for 130 s** |
| B | none applied (rows pending) | task 9, fireteam publish, lifetime 3 | open | after ~60 s |
| C | A + cinematic and trigger idle values | as A | open | -1 for 200 s |
| D | **live idle image** (below) | as A | open | **at the first trace** |
| E | as D | **none** (`D1_BYPASS` without `spawn`; `D1_FORCE_LIFETIME=1` only covers the unset getter during boot) | open | **at the first trace** |

- **The served player bundle links the player.** Row 0x4786C0E0/12/5 with the character id
  byte-reversed at +0x40 and +8/+9 set lands at the object's +0x218; +0x258 holds the id, the
  spawner's link (0x1195F0) binds the entity to it, and the local B copy reads `01 01 00 02` at
  +0x298 (the gate byte +0x299 latches).
- **The lifetime's other fields matter.** With only the state set the gate opens at state 3 and
  stays open, but no unit is created. With the live hosts' idle image (+1 -1, +2 true, -1 ids
  at +4/+0xC, empty hash at +8, the tail id/hash at +0x4C8, -1 at +0x4D8, an empty name ref at
  +0x4DC, empty hash at +0x4E4: D1 Reimagined's audited image, re-encoded through our layout)
  the unit appears at once. Which of these fields the spawner reads is not isolated yet.
- Run E is the first spawn on this runtime with no spawn stand-in: frame dump in world shows the
  Guardian first-person in the Cosmodrome at night with a sidearm and HUD (the ambient start, not
  the scripted revive: no cinematic is driven yet).
- Schema: the cinematic layout (0x8080254D) reaches `0x80804D0F` (16 x 8-byte ids), which the
  schema lacked; 24 such child types were missing. Decoded from eboot.bin's descriptors (format in
  docs/activity-host-sensors.md) and merged.
- Bench note: the class/appearance screens stalled every test without a test character, and a
  frame dump every 15 flips filled the disk (6 MB per 1080p PPM); dump sparsely.

Next: generate the bundle tables from the packages so the 99 rows come from content (retiring
`D1B_SENSOR_CLIENTS`), then remove P0013's task-9 and fireteam stand-ins from the default bypass
list, then the cinematic rows for the revive and the script runtime.

## 2026-12-10: patrol crash from renamed rows (fixed)

Reported from the account/items session: since 273f2a1 the Cosmodrome patrol (activity 93) crashed
a few seconds after in_world in 0x101EB30 (null descriptor, fault address 0x18) under the row
walker 0x2D0CD0, on a row whose A type handle (+0xC) is 0 while the frame said an image was
present.

- Cause: the backend renamed the activity bundle's rows to the group of the first player row the
  client sensed (a guess from 2026-10-15 that the client files the activity bundle under a key of
  its own). In A Guardian Rises the two are the same group (0x4786C0E0), so nothing changed. In the
  patrol the activity bundle is 0x0EC11855 and the sensed player row is in the global group
  0x4786C0E0: all 0x0EC11855 rows were renamed onto the global group and their images reached
  client rows of other types.
- Fix: rows keep their bundle's group, as the tables give it; no renaming. The player bundle is the
  lowest kind-12 row of the activity group, else of the global group (D1 Reimagined's rule; for A
  Guardian Rises both give 0x4786C0E0/12/5).
- Checked: patrol 93 from orbit (`D1B_PROLOGUE_DONE=1 D1_LAUNCH_ACTIVITY=93 D1B_ALL_ACTIVITIES=1`,
  521 declared rows) stays up for minutes past lifetime 3; A Guardian Rises still loads.
- Open: which kind-16 row the patrol's lifetime getter reads (the backend writes the activity
  bundle's 16:180; the global bundle also declares 16:3), and the patrol's spawn from served rows.

## 2026-12-11: the player spawns from content-derived rows (no research list)

The "24 declared rows vs the client's 99" gap was not missing bundles: the backend declared slice set
113's rows (the tables' start, where Bungie's host started the prologue) while our instance starts the
client in 112 (`Scenario::mission_start`, the stand-in until the revive cinematic is driven). The
tables' rows for 112 contain all 99 of the client's rows, A/B flags included, plus 40 it had not
bound (named harmlessly).

- Fix: rows for the instance's own start region, and rows added for each slice set the client
  reports loading (full lists for 20 s after).
- Run (imported Bungie.net account, `D1_LAUNCH_ACTIVITY=164 D1B_ALL_ACTIVITIES=1`, `D1_BYPASS`
  without `spawn`, no `D1B_SENSOR_CLIENTS`): 139 rows declared; lifetime 1 then 3 read "from the
  activity host"; the spawn gate open and the player's unit set from the first trace on.
- Bench: the test character switch is gone (real account data); the headless bench imports the
  research account (`d1-backend --data-dir data/backend import-bungie <membership folder>`) and
  pushes the menu cursor onto a character card with `D1_STATE_PRESS='character:signin:l@40+8,l@80+4'`.
- Same day, the Cosmodrome patrol (93, from orbit, same bench): lifetime 1 then 3 read from the
  activity host, unit set from the second trace on, no spawn stand-ins. The client loaded region 48
  besides the start (56); the backend added its 350 rows on the region report. A third instance
  (the public one the client moves into) had no start region of its own yet and declared slice set
  0 until the client's report added 56.

## 2026-12-12: the title-screen hang is a UI globals package that never loads

The 20 s forced accept (`D1_AUTOPRESS`, the intro-screen hang above) never got a run past the title
screen: in the two runs that needed it, the game stayed there for the whole run. Leaving the screen
(0x79D840) needs the accept flag and the current UI stage ready (0x788DF0 -> 0xAC55F0): the stage's row
of the UI globals table (0x279D158, one u16 per stage) masked by the bits of the UI globals packages
loaded (+0xFA, set by 0xAC5130 once each package's load handle reaches status 1 at +0x1B). Read from a
stuck process (`/proc/<pid>/mem`): stage 1 needs 0x5, loaded 0x1; UI globals package 0 (bit 0, tag
80884000, ui_startup_unpatchable) has status 1, package 1 (bit 2, tag 80892000,
ui_bootflow_unpatchable, package 0049) was requested (0xAC9DB0 made its handle) and stays at status 0.
So the accept is not what is missing: a tag load never completes. The forced accept is removed; after
60 s on the screen the intro hook logs the stage, its mask and each UI globals package's load status.
Where the load stops in the tag loader is not traced; the boot-flow hang in
[native-port-plan.md](native-port-plan.md) (a stall at `bootflow:bootload`) may be the same kind.
## 2026-12-12: both boot hangs are a job worker waiting on a GPU label that never completes

The title-screen hang (above) and the stall at `bootflow:bootload` have one cause. Reproduced by booting
repeatedly to the title screen (Dattowatto, `D1_AUTOPRESS=4`) with every core kept busy by spinning shell
loops: 2 stalls in 26 boots (one on the title screen with UI globals package 1 at load status 0, one in
`bootflow:bootload`); without the load, 0 in 8. In both, gdb's thread list shows the same thing:

- guest job worker `job #2/4` loops in `device_submit_queued_enhanced`
  (`enhanced/evil/shared/engine/source/engine/gfx/device_context.cpp`) on
  `while (int32_t(*completed label - globals->prev_label) < 0) if (!0x000FB860()) sceKernelUsleep(300)`,
  having taken the device's scheduler lock first when the device is threaded;
- the native GPU queue thread (`d1::gpuq::cv`) is idle, with nothing queued, so nothing will ever write the
  label the worker waits for;
- every other guest thread is idle on its semaphore or event flag (the job workers, `FILE ASYNC IO`,
  `ASYNC_0`) and the native file queue's workers have nothing to do.

So the frame's flip list whose label `prev_label` names either never reached the native queue or reached it
without its label write, and the game's own tag loads (the UI package) then wait behind the stuck worker.
Load makes it more likely, so it is a race between closing that list (`cmdlist_end_enhanced` kind 1 sets
`prev_label`) and the queue writing labels (`native_queue_submit`, `native/src/native_gfx.cpp`). Both files
belong to the renderer work; this is recorded for it, not changed here. The 60 s title-screen diagnostic
(`intro:` lines) now also logs the completed label and the ordering table's slot labels (`0x026E4840`).

## 2026-12-12: the Tower spawns once the host takes the client's sensed team

The Tower (activity 0, `D1_BYPASS` with `activities`, without `spawn`) applied the backend's lifetime
(1, then 3) but never spawned: the gate byte +0x299 stayed 0 because the bundle's A +0x38 (-1)
did not equal the player's team (+0x738, copied to obj +0x2C8), which is 0 in the Tower and -1 in A
Guardian Rises (0x4098E0's latch; D1 Reimagined's 14 Oct note).

- The client senses its player bundle in message 6 with the team at B +0x38. The backend now
  decodes message 6 entries whose B type it knows and takes the sensed 0x80802619 block into the
  player bundle's A, as the live host copied the bundle's B into its A.
- Tower run: "senses its player bundle: team 0", then `@0x250 0 @0x2C8 0 @0x299 1` and the unit
  set; no spawn stand-ins. The game was then killed for memory (7 GB bench), not by the game.
- A Guardian Rises rerun: team -1 sensed, spawns as before.
- Same bench, A Guardian Rises with no P0013 stand-in at all (`D1_BYPASS` without `spawn`, no
  `D1_FORCE_LIFETIME`): through orbit, cleanup and loading into the world, and the unit set from
  the first trace on. With the Tower and the patrol also spawning from served rows, `spawn` leaves
  the default bypass list (P0013 stays as an off-by-default switch for activities the host does not
  serve yet). An existing d1-native.cfg keeps its own `bypass` line; delete `spawn` there by hand.

## 2026-12-12: the prologue's revive plays and hands over to the highway

`D1B_PHASE_START=1` (P0032): A Guardian Rises starts in 113, where Bungie's host started it.
Run (imported account, `D1_LAUNCH_ACTIVITY=164`, no spawn stand-ins,
`D1_RENDER_RESOLUTION=960x540`), host log:

| time | event |
|---|---|
| +0 | lifetime 3; cinematic 992BB471/6/1 plays |
| +4 s | client incident 2681 (cinematic started): an overhead shot of the car graveyard, letterboxed, "Skip" prompt |
| +2 min | 891 (finished); /6/1 stops, /6/2 plays; 2681 |
| +3 min | 891; teleport request (1) to 112 |
| +3 min 10 s | the client's report: target 112; request finished (3) |
| +3 min 17 s | the client is in 112; request dropped |
| +3 min 21 s | 3403 (player trigger), 566 (player spawned); the unit set from then on |

- At 1920x1080 the first run was killed for memory (the bench's 7 GB cgroup) as the client began
  loading 112; at 960x540 it got through the hand-over and spawned, then was killed the same way a
  few minutes later. Not a game crash.
- Message 18 (client incidents) is decoded now; the in-world 3403 every second and 566 were in
  every earlier run, unread.
- Same switch on the first Moon mission (174, `act_moon_m1_launchtubes`, live start 9): its one
  phase-set cinematic (0x7029BD3D/6/0) plays (2681, then 891 after 100 s) and the client takes
  the request to 8 ("Starting teleportation to slice-set '8'", region 8 precaching, PAH data and
  ambassadorship assigned). Then region 8 never finishes loading: "Region 'PRV08.08' is not yet
  loaded; the slice-set-switch task is not possible yet" every 15 s for 10 minutes (0x780E60:
  the region's state from 0x3454C0 is 3, i.e. it is in the set at +0x847 and not yet in the
  loaded ones), after which the transition manager is disabled and a backend consumer reports a
  connection failure. In the prologue the same request reached 112 in 17 s. Not yet known why;
  the switch stays off by default.

## 2026-12-12: our own sensor bundle table; no bundle was missing

`tools/packages/sensor_bundles.py` decodes the activity bundles (class 0x8080076E) and their lookups'
host definitions from the packages. Its table equals D1 Reimagined's for all 1,575 bundles with
clients (after merging a slice set's lookup groups and leaving out heads with neither schema, type
56). The 117 bundles that table lacks, including 113's 0x80CB905A/0x80CB905B and the Moon's
0x80D56C7D/0x80D5E69A/0x80D4CC13/0x80D4C723, declare no clients. So the earlier note that three
global bundles were missing for 113 was wrong (they are empty), and missing rows do not explain the
Moon mission's stalled region 8. The backend reads the generated table.

## 2026-12-12: the phase start on two more missions

Same switch (P0032), 960x540, imported account:

- **Moon (174), second run:** the phase-set cinematic 0x7029BD3D/6/0 plays (43 s), the request
  moves the client 9 -> 8 in 10 s, and the player spawns (566; the unit set from then on). The
  first run's stall in loading region 8 did not recur; cause still unknown (intermittent).
- **Venus (184):** the cinematic 0x7B7AE5F8/6/0 plays (49 s), but the request's target, the
  bubble's base set 160, is one of the scenario's public regions (32, 72, 80, 120, 160, 224). The
  client heads there and joins a public instance (region 160) instead; region 160 then never
  finishes loading and the player does not spawn.

So "after the phase set's cinematics, go to the bubble's base set" holds where that set is private
(the prologue, the Moon) and is wrong where it is public (Venus). Where a mission goes after its
opening is the mission script's decision (its phases); the switch stays off by default until the
scripts drive it.

## 2026-12-12: player triggers from the client's incidents

- Message 18's incidents name rows by sensor client refs (`0x808004B1`: u32 group, kind + 1 in 7 bits,
  index + 0x8000 in 16 bits). The backend scans for them by its rows' groups; the scripts'
  `is_triggered` answers from the triggers the client reported. In A Guardian Rises, walking to the
  Wall fired `pt_first_obj` (992BB471/29/30) and the scripts moved on to the Breach phase. Details and the run:
  [mission-scripts.md](mission-scripts.md).
- A trigger served at arming 0 is reported about once a second while the player is in it; the host now
  re-arms a trigger on its first report, as the live host did.
- Bench input: `D1_STATE_PRESS` takes `W@<secs>+<x>/<y>` (walk to a point: face it with the right stick,
  push forward, jump when stuck; points in order). Player position: player globals `0x273EB28` +0x90.

## 2026-12-21: what the game's sound is made of

- **Codecs.** Every Wwise bank in the 01.33 packages (8,869, version 89): 96,929 sounds and 5,648 music tracks with
  a source, all Wwise Vorbis (plugin 0x00040001), all streamed. No ATRAC9 (0x000C0001), though the executable
  registers that codec at start (`00f034a0`) and runs its hardware decoder's batch each audio frame (`00f1beb0`)
  over an always empty list. No AJM instance was ever created in a run.
- **Speakers.** The mixer's channels are in mask order with LFE last (`00f04d80` fills the volumes by bit: 1, 2, 4,
  0x10, 0x20, 0x200, 0x400, 8); `00f135e0` writes 7.1 as L R C LFE, 0x10 0x20 (back), 0x200 0x400 (side), the
  order SDL and Windows use. `00eed100` holds the default angles: front 30, sides 100 (110 when there are only two
  surround speakers), back 142; stereo 45.

## 2026-12-22: the stall watch

- `block_detect_thread` (`0092a3d0`) looks every 5 ms at four watches (`027410d8`, 0x38 each): networking,
  networking_async, mainloop, submit. Only mainloop is armed (`00929a80` from `006e92b0`), with the limit of the
  settings record (`0034e400` + 4): 20,000 ms in the running game. Ticks: `0092b830`; time left out: `0092bb00` /
  `0092bc40`. Past the limit it called the fatal handler (`009489d0`, RELEASE_VHALT).
- Since P0092 it logs ("stall: mainloop hasn't moved for ..."), and the game goes on. Tested with the main loop held
  for 40 s a minute into a run: logged at 20.0 s, ended at 40.0 s, and the run went on to its end.
- That a run with 2 s frames was stopped fits the limit only if several slow frames held one tick; the reason those
  ticks took 20 s was not looked into.

## 2026-12-22: the language, and how the game stops itself

- **Language.** `language_init` (`00291870`) sets the wanted one; the sku manager (`001dd590`) takes it if the content's
  list has it (sku_config.txt here: mask 1117 = english, german, french, spanish, italian, portuguese) and else
  english. The list is not what is installed: this copy has packages for english only (117 files), so following the PC's
  language alone would leave a French PC without text. The port looks for the files.
- **The stop** (`009489d0`, RELEASE_VHALT; first argument the kind, then a format). Kinds 1 and 3 tell the player
  something (`0194c8d0` / `0194c880` by language), 4 nothing. It used to end here at its first progress report:
  `crash_progress` (`0005b0e0`) calls sceGnmSubmitDone, which aborted, so the message after it was never reached. With
  P0095 it runs to its end: tested by calling it 300 frames into a run with kinds 1, 3 and 4.
- **Content check.** A stop of kind 1 ("Problem reading game content") also sets a persistent flag (`00084300(4)`); the
  next start then verifies every package in `bootflow:package_registration` (`0079e740`; flag 5 set, 4 cleared when it
  passes) behind a progress bar. 45 GB took 18 minutes on the test machine, where it looked like a hang.

## 2026-12-22: trophies

- **The pack** (`sce_sys/trophy/trophy00.trp`, magic dca24d00, version 3, entries of 0x40 bytes from 0x60): 61 icons in
  the clear (TROP000..060.PNG, 240 x 240), the texts (ESFM) encrypted. The public list (exophase.com, platpursuit.com)
  is in the icons' order: 10 is "777", 36 to 38 the classes' emblems, 53 the wolf. 0-41 the game, 42-51 The Taken King,
  52-60 Rise of Iron.
- **The engine**: achievement n is trophy n + 1 (`002f14d0`; the platinum, 0, is nobody's). Asked for 3, 5, 10, 26 and
  27 through its own entry (`002f1630`) in a run, it unlocked 4, 6, 11, 27 and 28; after a restart it knew them and
  refused 10. When the game itself asks was not looked into: `00544210` does, for the investment system's achievements.

## 2026-12-22: one crash in lavapipe, not explained

- Window build on 31f0d2f plus the stats overlay, character screen: a segmentation fault in a shader lavapipe had
  compiled (its rasterizer thread; stack libvulkan_lvp.so+0x3e1350, +0x3e77f2, +0x3e0d85, +0x3e1012, +0x194edc), reading
  245,980 bytes past the address in rax (0x7f124f7c3400). Once in 20 runs of that scene (10 of the others with the
  overlay, 9 without: none). The overlay's image is 267 x 207 there, at most 226,304 bytes, so the read is not in it if
  rax is the image's start; its own code ran 3,000 frames clean under the validation layer. A game texture or target
  freed while a frame still read it would look like this, and on a GPU would lose the device. If it is seen again: the
  registers, and /proc/<pid>/maps from just before.

- **A second crash, 2026-12-24** (Breach, 30 ticks, as the world began): on the driver's queue thread, replaying a command
  buffer (libvulkan_lvp.so+0xfda20, called from +0x10bfd2 and +0xf8c2a). The code there drops a reference of the object at
  +0x60 of what looks like a pushed descriptor set, made for that replay; the pointer was 0xf3e45ad8. Looked for a cause of
  ours on 2026-12-25: the same scene under a heap checker (freed blocks filled with a pattern and looked at every 5 s, about
  760,000 at a time) loaded and ran 16 s of world without a write to freed memory or past a block's end. Making and
  dropping descriptor sets goes through one context of the driver's (device+0x1978), and no lock was seen around it, while
  the renderer's own threads reset descriptor pools: a race in lavapipe would explain it. Not proven, not reproduced.
- Validation here needs `VK_LAYER_DISABLES=VK_VALIDATION_FEATURE_DISABLE_UNIQUE_HANDLES_EXT` beside `D1_VK_VALIDATION=1`: the
  layer Ubuntu 24.04 ships (1.3.275) doesn't know Vulkan 1.4's `vkCmdPushDescriptorSet` and passes its own handles on to the
  driver, which crashes. 08600, 08718, 08719 and 06061 are then its not knowing push descriptors and local reads.
- Not explained: one of three such patrols (2026-12-25) also had 49 `InvalidImageLayout` errors at submission (an image expected
  in GENERAL, still UNDEFINED); the other two, 1 and 2.5 minutes of world, none. New images are set up on the upload list, sent
  ahead of every list, or on the main recorder; no list was sent while that one was open. If seen again: which image.

## 2026-12-22: voice chat

- **Two layers.** `voice_globals` (`0282eda0`; tick `00b43660`) decides who hears whom: it mutes and unmutes talkers by
  the fireteam, the player's settings and mutes, and puts frames into the session's packets (`00b4be30`, at most 19 wait
  for a send; a 20th drops them all). Below it the voice engine (`00b48280`..`00b49c00`) has one local talker, 20 remote
  ones and the voice library's ports.
- **A packet** holds records of 0x15 bytes: 16 bits (size in the low 5, number in the high 11) and at most 0x13 bytes of
  sound. Any codec fits. The console's encoder ran at 7,300 bit/s.
- **Where a voice is heard** is the player's setting (`00ae39e0` + 0x20; `00b44400`): on the headset (`0282ee49` = 0), in
  the game's sound (`0282ee48` = 1, by a Wwise source for each talker, `00b449f0`), or both: 1 (the default), 2 and 0. Checked by recording the game's
  mix in two instances: a voice is in it with 2 and 0, not with 1. The port plays "both" once when it is one device.
- **Two instances in one fireteam, in orbit** (one backend, `D1_NET_ID` 15 and 16, each with a voice of its own pitch from
  `D1_VOICE_MIC`): the game unmuted both by itself and each heard the other: 962 frames sent and 968 heard in a minute,
  pitches 216 Hz for 230 and 130 Hz for 140 (the measure reads low by the same share for both).

## 2026-12-22: voice at 48 kHz, 64 kbit/s

- **How much voice the console's network carries.** The voice part of a packet has 512 bytes (a stack buffer of the caller of `00af9c50`, the
  0x200 in `00b05280`). In orbit it goes with every packet, but to a machine in the world only at the tuning's +0xb0
  (`[02802130]` + 0x3150): 5.0 a second, read from a running game. So 20 kbit/s at most, in lumps of 200 ms. The first
  version of P0098 (100 frames of 19 bytes a second in a queue of 19 that is emptied when full) would have lost speech
  there; it had only been run in orbit. Now voice goes with every packet of the game's (tuning +100: 30 a second).
- **Voice is taken out of the game's share**: bits beyond the sender's +0x3158 (filled at +0x3108 bits a second; 0 in the run) go to
  +0x3168, and `00b0afe0` makes the game's own packets smaller for them. The PC's voice credits itself.
- **A bug of the original's**: `00b4ce20` reads 0x131 bits (39 bytes) into 30 bytes of its stack for a record marked "in order" but not
  whole. No console sends one, but anyone could: the stack guard then ends the game. The PC doesn't use that reader.
- **Two instances at 48 kHz.** In orbit at 1-2 frames a second a packet leaves only once a tick, so most frames grow old and the rate goes
  down to 16 kbit/s; when the games ran faster while an Earth patrol loaded, player A heard B 60% of the time (B speaks 75% of
  it), at B's pitch: 3,472 frames in the minute the patrol began. Then B stood still for 127 s for want of memory and was dropped by the
  session. Voice at full speed in the world has not been run.

## 2026-12-23: who plays, and what still holds the NP Toolkit
- The sign-on token: 02655ce8 is a small state machine (002a6820; states named by the executable's type names: initializing, checking
  cache, sending request, updating cache, complete). "Sending request" fetched a PSN authorization code and traded it for a token at
  `/2.0/oauth/token`. The sign-on request carries the reply's JSON verbatim; the backend reads only `"access_token":"d1b-D1NATIVE-<name>"`.
  The backend's OAuth route (psn.rs) is no longer called by the enhanced build. Players were also registered there; the friend
  list request and the BAP hello do the same, through the same slot_of, so slots don't change.
- 02651a38 asks every so often whether the online service lets the player in; 02651af0 holds the answer, read only by
  002467a0 and 00247470.
- A user's rights (+0x50): bit 0 signed in, 0x70 not restricted, 0xc000 subscription, 0xc0000 restricted content, 0x100000 came
  online, 0x1000000 checked, 0x2000000 the check failed.
- 002c2350..002c4ec0 are Bungie's web API tests (webapi_test_suite_setup, webapi_test_json_request, ...), registered by a static
  initialiser (002c5160) in a list (01ac80a0) that nothing in the executable reads. (002b7e90 / 002b7f40 register the json tests
  in the same list.) So 002c1010 has one real caller, the network tick 00ae3a40, and imports called from there are dead code.
- The toolkit's API that the engine still calls, besides start and stop (00294bb0, 00295430) and its JSON and future classes:
  00f8f840 <- 002b5930 (c_marketplace_product_info_async_task; service 9), 00f91610 <- 002b92a0 (c_platform_friends_platform_async_task;
  service 7), 00f91870 <- 002b8c40 (from 002b3030 <- 00ae3a40, each network tick; service 0xb), 00f91d00 <- 002bc390
  (c_platform_player_properties_platform_profile_async_task; service 10). The toolkit's own send (00f9a590) is service 2, function 0x40.
  The start is 00294bb0 (called by 00294610), not 002a6a00, which is the sign-on's token.
- The toolkit's callback (00294e40) raises network events for the engine: network down / up (0, 1), sign-in state (2, 3 -> 0xc) and
  others. What replaces the toolkit must raise the ones that still mean something on a PC.

## 2026-12-23: what the game asks about its installation

- **Content manager** (`*01afab00`, tick `000b8b20`): five pools of containers: cache, CDN, marketplace (keys 0xB.......), patch, entitlement (0xE.......). The content check (`0079bda0`) asks for all five lists (`000b9350`), then compares them with the server's manifest (`001e3720`); a container that is missing counts as something to download (`001e8c80`).
- **Ownership** (`0059f520`): in its states 4 and 5 the game makes its own list of offers: the entitlements, 0xE0000002 (paid tier) and 0xE0000001 (full game, when `00296990` says it isn't the trial).
- **PlayGo** is only a count of chunks left. With 0, `001e58e0` makes nothing and no installation is shown.
- **Erasing downloads**: `000b9130(1)` asks, `000bb170` does it once no container is in use: after a failed install (`001e35f0`, `001eb050`), on the start screen when a sentinel file is found (`007a0950`) or two buttons are held for 5 s (`007a0c20`).
- A compiler trap: `engine/tag/tag_object.h`'s `tag_object` added to a pointer, so clang dropped a null check on its
  result (the replay test caught it). It computes with numbers now, as `tag_data` (tag_handle.h) did.

## 2026-12-23: the network on a PC

- DemonWare's sockets never block (012a2c10 is called with 0, 1; 012a8110 with 0), and nobody sets their buffer sizes, so play had
  Windows' default 64 KB.
- An overridden read costs one system call. Before: a poll, a look-up of the socket number under a lock, then the read; each send of a
  datagram also took a second lock and a map look-up for a log line, and each BAP send copied its parts into a string.
- Windows fails a datagram socket's next read after a packet sent earlier found no one (SIO_UDP_CONNRESET). DemonWare got "failed"
  for it. Switched off, as is the same for expired packets (SIO_UDP_NETRESET).
- The local address was 10.0.2.15 on every PC, and it is the host address in a session's data: two PCs could not have found each
  other. It is now the address the PC reaches the backend from (or its default route's, with a backend on the same PC).
  There is no relay and no STUN answer in the backend: play works on one PC and should on one local network, not across routers.
- Winsock's select reports a failed connection; WSAPoll did not before Windows 10 2004. The old code used WSAPoll.
- The backend's BAP listener (backend/src/bap.rs:132) does not set TCP_NODELAY on accepted connections. Suggested:
  `let _ = sock.set_nodelay(true);` after the accept.
- Wine puts every 127.0.0.x at 0.0.0.0: two D1_NET_ID instances cannot run under Wine.
- Two instances (D1_NET_ID 15 and 16) at 640x360 formed a fireteam in orbit over these sockets. At 0.4 frames a second the
  same join runs into the game's own limit of 17 s, after the encrypted handshake has gone through.

## 2026-12-23: NP Toolkit is dead code

- **How it was shown.** `tools/live_imports.py` follows calls and references from the entry, the static initialisers and every
  address the port's code names. A table in data counts only when live code or a live table refers to it (relocations give the
  pointers; objects are delimited by the addresses anybody refers to). With `00294bb0` replaced nothing reaches the toolkit's
  code: 171 imports have no live caller. A simple call graph can't show it, since the toolkit's vtables look like any others.
- **What the engine asked of it**: friends, presence, the profile (`002bc390`, no caller left) and the store's product look-up
  (`002b5930`, run only by `002b5620`). Its events are raised by the engine's own functions now; "sign-in changed" (0x0c) is
  the one the start raises, since the toolkit's thread did.
- **Friends on the backend** are the players it knows. A friend's presence holds the fireteam session's 78 bytes of keys.
- **Two instances** (friends of each other through the backend): each lists the other, sessions are made, read, joined and left
  under the backend's ids, and the fireteam forms, with no toolkit in the process.

## 2026-12-23: what could go wrong on Windows, looked for

- The backend wrote account.json in place at every look at an account, and is killed with the game (job object): killed 25 times
  while saving a 400 KB account, 11 times the file was cut short, read as an empty account at the next start and written over.
  Now 0 of 25 (backend/src/saved.rs). Damaged files are kept as account.json.damaged<n>, a copy at most a minute old is account.json.bak.
- VirtualFree(p, 0, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER) is refused (error 87) under Wine; the size must be given, as in
  Microsoft's own example. Nothing the engine released was released.
- pick_va only went on: after 16 GiB of pages in all it reached the executable at 0x800000000.
- Wine 9 commits every thread's whole stack, so it hides missing stack probes: see "to look at" below.
- Not confirmed, not changed: std::thread stacks on real Windows start with 4 KB committed; the game's code has no stack probes. Only FileDeviceCallback runs game code on such a thread (000f58d0, small frames today). If more is ever run there: commit the stack in enter_engine_thread.

## 2026-12-23: invitations into a fireteam

- **Sending**: the contact menu (00a2de80) calls 00b27830 (`network_fireteam_session_invite_player`), which wants a fireteam, its
  keys (00b69040) and no invitation under way (002b49b0), then opens the console's screen (002b47a0). Event 0x29 says it was
  sent; no listener's mask has it.
- **"Join this session" has a type** (FoundSession +0x88, "invitation type" in the log text): 0 by an invitation, 1 by the
  session. Type 0 passes the joinability check (00955ef0) for fireteams that take friends only (+0x26 = 1) or invited
  players only (2); 3 is closed to all. The port sets it only for an invitation the backend has confirmed. F10, D1_JOIN_TEST and
  a friend's session stay type 1.

## 2026-12-23: what the last scattered console calls were for

- **What sceKernelMprotect protects**: two 10 MB buffers of zeroes (026e3d80, 026e3d88) that 007ebc40 allocates before the frame
  packet ring (026e3da0) and after the visibility buffer (026e4040). Nothing reads them: they are guards. Read-only, so a stray
  write near the rings stops the game at the write. The server's configuration can lift it (001db470 -> 007eced0, its byte
  +0x78). Whole 64 KB units inside them are protected.
- **The web API tests are run by nobody**: 002c5160 (a static initialiser) registers them through 000ac280 into the list at
  01ac80a0. That list is named by 000ac020 alone, whose three callers (000ac280, 002b7e90, 002c4ec0) only add to it (000ac060),
  and the hook 01ad40a8 that 000ac260 calls is never set. So 002c2350 and 002c4550 are dead, and with them the last callers of
  sceNpGetOnlineId, sceNpSetNpTitleId and sceRtcGetCurrentTick.
- **002b5930 and 002bc390 are dead**: the run functions of the jobs c_marketplace_product_info_async_task (in 0266d6b0) and
  "Platform Profile Async Task" (0266f410). Jobs of that kind run only once 0023afb0 has queued them, and every caller of it is
  overridden or dead.
- **What 002962a0 writes** (02653a62, 02653d58, 02653e84, 026540dc, 02655270, 02655300) is read only by 00296240..00296280, for the
  toolkit's start, the sign-on's token (both replaced) and the tests.
- **00069720's epoch is ten days off** a Windows FILETIME's. Kept; only the random id of a crash report is made of it.
- **000b5b60, 000b69e0, 000b6b70, 000b6410, 000b5940** are Doug Lea's malloc 2.8 (mspace_malloc, realloc, memalign, free,
  create_mspace_with_base) with 0x20 bytes of header and no system memory. No live code reads errno any more.
- **009489d0** ("release_vhalt") is how the game stops itself; it writes a crash report with 0009c3d0 and 000c0820.
- **008062a0** (the GPU watchdog) is started only by 008061a0, which is overridden (P0041): the thread does not exist.

## 2026-12-23: Oodle's platform layer

- The engine's settings for Oodle (0006bb90 through 0126ded0(version, settings, 0, 0)): log off, allocation tracking off, workers 0,
  the file queue without a thread. OodleWork_Init and OodleIOQ_Init still run and make their mutexes and an event.
- The decoder (0126c8c0, 0126ca00) takes no lock. It reaches the platform layer only to report bad data, through the log's level.
- Nothing in the executable waits on the work manager's condition variable (01275730): it is only broadcast (012757a0). Its sleepers
  wait on events (0128ab20). So the PC version has no condition variable there.
- Every one of the library's thread priorities ends as 767 (B0237).

## Checked
- Mutations: 108 for the threads and the semaphore, 114 for the files, and 18 rewritten or repeated ones. What survives changes nothing:
  thread_create's second store of the record (it stores the same pointer again); the name given to a held-back thread's semaphore
  (only a log's); directory_next's `<` as `<=` (one entry is read past the end, and the next test turns it down).
- The thread overrides on the real host_sync.cpp, in a program of their own (not kept): four threads held back and started, 400,000
  turns each under the mutex (taken twice) and the work manager's lock, the event's poll, timed and endless wait.
- Syntax of the enhanced and the changed native files for Linux and Windows (llvm-mingw). file_device_test passes on Linux.
- NOT checked: a full build, the game, Windows at run time.

## 2026-12-23: the web request object

- The engine has one object for web requests (made by 0009ea30, kept at 01ac7eb0), derived from DemonWare's bdHTTPWrapper: a queue of
  four jobs (0009e100 download at an offset, 0009e220 upload, 0009e320 post) and the thread "_DW HTTP Processor" (0009ee20),
  which does one at a time. 0009e610 cancels one. DemonWare's bdAuth has a wrapper of its own (+0x148).
- bdHTTPWrapper: +0x28 state (1 running, 2 done, 3 failed, 5 being made), +0x2c what to do (1 PUT, 2 GET, 3 DELETE, 4 COPY,
  6 POST), +0xbc bytes, +0x4fc status, +0x500 why (1 certificate, 2 no such host). An upload and a post want 200 or 201, a delete 204, the others 2xx.
- The port's old sceHttpSendRequest made one whole request out of each call, so an upload of more than 10 KB, or through a reader,
  arrived as several requests; sceHttpAbortRequest did nothing; an answer cut short counted as whole; and a download continued at an offset
  was given the file from its start, because the backend knows no ranges.
- The X-D1-Original-URL and User-Agent headers are not sent any more; nothing read them.
- "Findings" lines 599-602 (libSceHttp is HLE) are history now.

## 2026-12-23: the middleware's threads

- **The spin-then-lock pattern** (`0021aa20`..`0021ba20` and 33 more) is Havok's hkCriticalSection::enter, inlined: `spins` tries with
  PAUSE between them, then a lock. The functions at 0021axxx are Bungie's c_havok_thread_safe_allocator (name in the binary), which
  guards the two heaps of Havok's cloth (0084c4b0: 18.1 and 2 MB), with 400 tries.
- 00ffe380.. is CRIWARE's (its "E2012..." messages), used only by the movie decoder.
- NP Toolkit's future objects outlive it: static initialisers (002b5a80, 002bc5e0) make five. Nothing completes or awaits one.
- DemonWare's stopwatch was the wall clock, so a clock set back froze its waits.

## 2026-12-23: Havok's base library

- The callers: the engine's Havok wrapper `00242ce0` starts it (heaps, error handler, file system object, job queue
  `*02641690` made by `00212620`), `00242b90` ends it; the job queue and the clock serve the cloth (`0084d710` "cloth:solve",
  `00cf6dc0`'s jobs `00d92d70`, `00ddb030`).
- File layer: **not used**. `*0291f100` is written by `00c33670` (start), released by `00c337b0` (end), and its address is put in the
  list of singletons by `00c3a460`; `00c33320` / `00c334f0` walk that list to make and to free, calling nothing else. No other
  code or data has the address, and the virtual tables `019eedd0`, `019eee50`, `019efb10`, `019efb90` are only named by the
  functions reconstructed here. live_imports.py called the 13 imports live only because the table of the file system is.
- The clock: used each time a cloth simulation job runs. The time goes to the job's buffer (+0x2c) and from there to the cloth's
  simulation (`00cf5bf0`, +0x1c); I did not trace who reads it there.
- hkSemaphore: made with the job queue at start; waited on and signalled by the queue (`011cbdc0`, `00c3c4b0`, `00c3c5a0`),
  always by one, maximum 1000.
- `00c35430`, `00c388e0`, `00c38950`: only from the destructor `01012e00` of `c_runtime_memory_system` (exit). `00c3bd20`: from
  `00212740`, when Havok is ended.

## 2026-12-23: Wwise's threads, and what delays a sound

- **Which exist.** `AK::EventManager` (the audio thread) and one `AK::IOThread` for the one streaming device (settings in `007c0a50`:
  scheduler 2, deferred; reads of 32 KB, 8 at once, 380 ms of sound kept ahead for each stream, 30 MB of memory, 5 MB of it for
  starts of sounds kept loaded). The third, `AK::BankManager`, is compiled in and never made (`018fb904` is 0; `00eb8ef0`
  sets it so and `007c3de0` leaves it): banks are loaded by the thread that asks, and all of its events and condition variables
  (`00ef2da0`..`00ef3480`, `00f0bd10`..`00f0c270`) are dead code.
- **What wakes the audio thread: only the output.** `00f03290` runs rounds of `00ebc4d0`: the commands up to the game's last mark,
  one frame of 1024 samples (`00f03b90` always answers 1), the wait for the device (`00f03550`). The event the game sets with
  every batch (`000f5be0` on the queue's +0xa8) has no waiter anywhere.
- **A sound's delay**, from the game's call to the device: until the next round 0 to 21.3 ms (10.7 on average: commands are taken
  once a frame, right after the wait, so nothing is gained by waking earlier), then what P0085 keeps ahead and the device's own
  (13 to 35 ms with a 2.7 ms period, 35 to 57 with 10 ms). A frame of 256 would take 8 ms off the average, all
  of it from the wait (a sound starts at the front of its frame, so the frame's own length doesn't delay it). It is compiled into about 25
  functions; that is the one real step left for latency.
- **No fixed sleeps or timed waits** in Wwise while the game runs. Its one sleep (usleep, 100 ms, `00f27f10`) is at the end; every
  other wait is on a condition or an event without a limit. So Windows' timer granularity can't add delay here.
- **Priorities.** The console ran both threads at 0x100, above all of the engine's (700), the audio thread on cores 4 and 5 (mask
  0x30). The PC version kept the numbers and gave them no effect, but for the audio thread's MMCSS task (P0085). The I/O thread
  had to wait its turn behind the job threads: it only matters when all cores are busy, when a thread of the same priority may
  run its whole quantum first (some 15 to 30 ms on Windows). Streams have 380 ms in hand, but a sound that starts has none unless
  its start is kept loaded. It is above normal priority now (Windows only).
- **The global lock** (`0294cfe0`) is held for a whole frame's mix and let go in the wait. Loading a bank takes it for each object
  of the bank (`00ec3c70`'s callees), on the thread that asks for the bank: a load that meets a mix waits for it, and a mix waits
  for one object at most. The other places that take it are the audio thread's, unloading a bank (`00ec1340`), and start and end.
  How long a mix takes on a PC was not measured; that is how long such a load can stand still.
- **The sounds' file reads** go into the engine's own queue at priority 2; everything else that reads packages uses 1
  (`00083c40`'s sixth argument). The queue's report (00080000.c, the loop from 5 down) lists higher numbers first. Not followed
  further: whether the PC's file service (2 workers) keeps that order when it is full.
- **A full command queue** (B0249) makes the console's game thread go round at full speed for up to a frame. The queue holds 256 KB,
  so it takes a burst (thousands of commands between two frames).

## 2026-12-23: a plan for the locks inlined in 238 functions of Wwise's (not done)

Counted in the disassembly of 00e59000..00f28400 and 01210000..0123ffff: 313 lock calls and 368
unlock calls (57 of them tail jumps) in 238 functions, two locks and two unlocks of them not Wwise's, all `CALL`/`JMP` rel32 to four import stubs (012ab110, 012ab120, 012ab500, 012ab510).
- A few more of Wwise's lie at 01009cb0..0100a040 (found by the dwthreads branch), outside these counts: the site table must scan the
  whole executable.
- Overriding the stubs would be the thin emulation the owner rules out. Reconstructing 238 functions, most of them mixer, music and
  hierarchy code, only to change their lock is a decompilation of Wwise, and would leave them exactly as they are.
- **Proposal: replace the calls, not the stubs.** Wwise's `CAkLock` is a class whose whole interface is Lock() and Unlock() with no
  result; every PC version of Wwise has its own body for it, a CRITICAL_SECTION. So each of the call sites becomes a direct call of
  the PC's lock (`ak_lock(slot)` / `ak_unlock(slot)`): `records/wwise_locks.tsv` lists every site (address, kind, the slot's
  origin), and the loader, before the game runs, checks the five bytes at each and points them there. The slot holds the
  PC's lock itself (an SRW lock with owner and depth, 8 bytes and a side field, or the pointer to a CRITICAL_SECTION with a spin
  count), made by overrides of the functions that create it. That is what a build of Wwise for the PC is at these calls, and no
  Sony name, code or handle is left at them.
- **Proof sketch.** (1) All sites: a linear scan of the code for rel32 to the stubs, checked against `tools/live_imports.py` (which
  also sees references through data); after the patch the four imports must be FREE. (2) No result is used: scanning on from
  every call until eax is written or the function calls or ends, eax is read at 4 sites only: 00e592a0 / 00e592d0 (called
  from 00e58e20..00e74c60 and 00ffd320.., CRIWARE's lock, native on branch native-dwthreads, P0118) and 0123eb90 / 0123ebf0 (nor these). At 4 more the function returns right after an unlock (00ec11d0, 00edcda0, 00f0bfb0, 00f0c270) and 57 sites
  are tail jumps: for these show that no caller reads eax, by the same scan at their callers. (3) Every slot was made: a slot's
  origin is a field at a fixed offset or a global (the table's third column); the creators are 00e96360, 00e9a2c0, 00eb8700,
  00ebb1c0, 00ec1410, 00eca810, 00eed5d0, 00eeffa0, 00f0c520, 00f209c0, 00f21c20, 00f22870, 01217be0 and P0115's. Join the two by
  the object's type; a slot without a creator would be a static initialiser and must be made at start. (4) Recursion: read in
  the 13 creators: every lock is type 2 (recursive) but the ones beside the condition variables, so the PC's lock is recursive. (5) A check in the game: a debug
  build counts lock depth per site and traps on an unlock by another thread.
- Size: about 13 creators and as many destroyers to reconstruct (small, one pattern), the table and a loader step of some 60
  lines. The posix pair is used by the I/O thread's lock only (00f27dc0's), 23 functions.

## 2026-12-23: a plan for the TLS emulation (step 1 and the stack guard done the same day, P0122)

**What there is** (measured on the 01.33 executable, every one of them):
- PT_TLS: 0x1ff0 bytes, alignment 8, no initial data (all zero).
- 2,542 accesses in 924 functions, and every one is the same 16 bytes: `mov rax, fs:[0]` then `add rax, [rip + slot]`. No other
  use of FS. 45 slots (01a1f168..01a200d0) hold the variables' offsets (-0x1ff0..-8) and are read by nothing else.
- 43 of the variables are used by 1 to 14 functions each. Two are used everywhere: -0x60 (01a1f268, 1,154 accesses in 542
  functions) and -0x50 (01a1f290, 1,206 in 337), inlined in what looks like the physics middleware (not checked).
- No relocation of the executable asks for a module id or a dynamic offset, and `__tls_get_addr` is imported but never
  called: `pc_tls::DynamicBlocks`, `tls_get_addr`, `t_dtv` and its HLE row are dead now that no other module is loaded.
- The port's own readers go through `guest_thread_pointer()`: thread.cpp (both) and main_loop.cpp, with a slot's offset.

**What it is**: on Linux that pair is what a compiler emits for a thread_local of the program itself; the slots are what
a linker relocates (R_X86_64_TPOFF64). The emulation is only that the loader gives each thread a block of its own instead.

Step 1, one commit, no new reconstruction (removes about 150 lines, `pc_guest_tls.h` and its test):
1. In runtime.cpp: `alignas(64) static thread_local uint8_t t_game_tls[0x2000]` in the program itself, so each thread has it
   from the system, zeroed, and gives it back when it ends (today 0x1ff0 bytes and more leak for each thread).
2. Linux: at load, add `(t_game_tls + 0x2000) - __builtin_thread_pointer()` to each of the 45 slots (a table of their addresses, checked:
   each value in -0x1ff0..-1). The code is not patched at all: FS:[0] is the host's own thread pointer. `arch_prctl(ARCH_SET_GS)` goes.
3. Windows: FS:[0] means nothing there, so the 9-byte load stays rewritten to `mov rax, gs:[0x1480 + 8 * slot]`, a TlsAlloc slot. What
   goes is the Tcb: the slot holds the end of the thread's t_game_tls. (The PE form, `gs:[0x58]` and the module's index, needs
   more than the 16 bytes; a call out would break the "no stack use" that leaf functions may rely on.) Set the slot in a
   TLS callback of the program (.CRT$XLB, DLL_THREAD_ATTACH), so that any thread has it before it can enter the game's
   code. Check first that MinGW's thread_local is usable in the callback (GCC's is emulated with a lock and malloc: then
   allocate the block in the callback with HeapAlloc and free it at DLL_THREAD_DETACH).
4. `guest_thread_pointer()` becomes the thread pointer the slots are relative to (Linux: `__builtin_thread_pointer()`; Windows: the
   slot). Delete `tls_create_thread_block`, `tls_set_current`, `tls_destroy_thread_block`, `Tcb`, `HostThread::tcb`, and the calls in main.cpp:94,
   file_device.cpp:233, host_sync.cpp:228, with the stubs of four tests in native/tests.
5. Checks: a ctest that maps the 16-byte pair in executable memory with a slot, runs it in two threads and compares it with
   &t_game_tls; the count of patched loads on Windows == 2,542 (it is logged today: make a difference fatal); thread-exit
   destructors (pthread keys run after the trampoline returns: static TLS is still there on both systems, but see that the
   Windows callback's detach frees after winpthreads' destructors, or leave the block to the OS); a thread that the game
   did not start entering the game's code (file_device's completions); memory over an hour (the leak gone).
Risk: small on Linux. On Windows the order of callbacks at thread end is the one open question.

Step 2, over time: each of the 43 small variables goes when its 1 to 14 functions are reconstructed (thread_current 000f7bd0 and
thread_entry 000f7c50 own -0x1078; 000f7940 / 000f7960 own -0x1100; and so on): it becomes a plain `thread_local` of the PC version. They are
listed below. The two
inlined ones stay as long as those functions are the original's code; after step 1 they are ordinary TLS on Linux.

**The stack guard**: 26,030 loads of the slot 01a1f100 and 15,533 callers of the stub. It is the compilers' own stack
protector (the same two names as in libssp and glibc), not a console interface, and it stays as long as the original's
code runs. What to change:
1. Move both out of `hle_kernel.cpp` to the C runtime (`pc_libc_process.cpp`), and bind them there: today `native_c_runtime` is asked
   only for the library "libc", so ask it for these two names of "libkernel" too. Then they are not HLE.
2. The guard's value is the constant 0x2B992DDFA23249D6, the same in every copy of the port, so it guards nothing against
   data made for it. Fill it once with 8 random bytes (getrandom / BCryptGenRandom), the lowest byte 0, before link_all and
   any thread, and never again (frames on the stack hold it).
3. `__stack_chk_fail`: log the caller's address (describe_addr of the return address) and go through the port's crash
   report instead of `_exit(134)`, so a smashed stack can be found.


The slots (slot, offset, functions):

```
01a1f168 -0x1ff0 00068600
01a1f170 -0x1f88 000694d0
01a1f178 -0x1f80 00079a30
01a1f210 -0x1468 000e9fa0
01a1f218 -0x1110 000ed060
01a1f220 -0x1108 000f69a0 000f6a10 000f6ac0 000f6b00
01a1f228 -0x1104 000f69a0 000f6a10 000f6b00
01a1f230 -0x1100 000f7940 000f7960
01a1f238 -0x10fc 000f7990 000f79e0
01a1f240 -0x107c 000f7990 000f79e0
01a1f248 -0x1078 000f7bd0 000f7c50
01a1f250 -0x1070 000f81b0 000f82a0
01a1f258 -0x1068 000fc440 000fc460 000fc480 000fc4a0 000fc4e0 000fc500 000fc520 000fc540 000fc560
01a1f280 -0x1000 002117f0 00211950
01a1f2d0 -0xff8 0023c9b0 0023cf70 0023cfa0 0023cfd0 0023d100 0023d130
01a1f2e0 -0xff0 002487e0
01a1f2e8 -0xf88 0024c180 0024c1c0 0024c220 0024c2b0 0024c4f0 0024c560
01a1f310 -0xf78 002a35d0
01a1f380 -0xf3c 002e9f90 002ea0f0 002ea1a0 002ea230 002ea4b0 002ea530 002ea610 002ea6a0
01a1f388 -0x538 00327c40 00327d60 00327e50 00327f00 00328240 003282b0 00328350 01031ee0 01031fe0
01a1f390 -0x530 00327c40 00327d60 00327e50
01a1f3a8 -0x52c 00342a30
01a1f3b0 -0x50c 00342ab0 00342af0 00342b80 00342cf0
01a1f3b8 -0x4fc 00342af0
01a1f3c0 -0x4e4 00342b80
01a1f3c8 -0x4b0 00342cf0
01a1f418 -0x490 00594430 00594460
01a1f4b0 -0x488 007c9160 007c91b0 01055c70
01a1f4c8 -0x380 007e3860 007e38c0 007e3910 007e39a0 007e3a00
01a1f578 -0x378 0084c7f0 0084c970
01a1f5c0 -0x370 00929aa0 009332e0 00933690 00933950 00933b60 00ae2a80
01a1f5c8 -0x36c 009332e0 00933b60
01a1ff80 -0x368 00b4d990
01a1f268 -0x60 542 functions
01a1f288 -0x58 002117f0 00211950 00242a60 00242b90 00242ce0 00242de0 00242ea0 0084c7f0 0084c970 00c3b730 00c4ffc0 00c55be0 00c679e0 011cbdc0
01a1f290 -0x50 337 functions
01a20088 -0x48 0126e4e0
01a20090 -0x40 0126f890 0126f990
01a200a0 -0x38 01273f80 01273ff0
01a200a8 -0x30 01274140 01274160 01274180 012742d0 01274500 012746a0
01a200b0 -0x28 01274d00 01274e70 01274ef0 01275020 01275100 01275250 01275290 012752d0 01275340 012754a0 01275680
01a200b8 -0x20 01276420 01276500 01276530 012766b0 01276920 01276e40
01a200c0 -0x18 01276660 01276680 012766b0
01a200c8 -0x10 012766b0
01a200d0 -0x8 01277560
```

## 2026-12-23: a crash and a hang from the shader check, and sound mixed too early

- **The shader check opened its Vulkan device over the game's.** It runs in the background on an instance and device of its own, but
  the Vulkan functions were one set of globals: opening it (no window, so no surface functions) set the renderer's
  `vkGetPhysicalDeviceSurfaceSupportKHR` to null, and gave the renderer the other device's functions for the rest. In a build with a
  window: the main loop stood still for good at sign-in on the first launch (when the check begins, after the shaders are compiled), and
  every later launch until the check was done crashed at its start. A build without a window doesn't show it, which is what the patrols
  run. The check has its own functions now (`check/vk_check.cpp`). To see such things, run `build/window` under Xvfb, too.
- **Sound was mixed too early.** The game's mixer was woken as soon as less than a period and 256 samples were queued, up to 15 ms before
  its frame was needed with a 10 ms period, and two periods stood in the device's buffer. See the inventory, Audio, Delay.
- The Windows output runs under Wine against PulseAudio's null sink: a sine recorded from it had no gap in 45 s. Under load that sink
  itself loses samples, with the old code as with the new.

## 2026-12-23: middleware's inlined locks (P0123)

- 1,120 sites: 824 lock and unlock, 54 try, 45 made, 67 ended, 30 of condition variables, 100 of attribute objects. Every mutex's kind is
  plain at its creation: 33 recursive, 12 error-checking (no attribute).
- The listing lacks some code: what follows a call that Ghidra took for one that never returns (perror here), and the landing pads of C++
  exceptions. One lock call was in such a place (`00c40b25`), found by searching the bytes for calls of the stubs. The same search for all
  other retired imports finds nothing else: only the C++ runtime is called from unlisted code.
- Two readers look at the console's own codes (`00fd8350`, `00fd83b0`, in NP Toolkit's lock wrappers): dead code, and -1 takes their path
  for a failure.
- **Sound was mixed 11 minutes ahead** (from `51a6eab`, found with this step's window run): the schedule of the mixes counted a device's
  periods from time 0 until the device took its first samples. PulseAudio took a while, every mix looked overdue, and the game mixed 32,768
  frames of silence at once (0.7 GB); then it waited for them to play, Wwise's command queue filled, and a job that wrote to it stood
  still: signing in never ended. Windows' device starts at once, so there it would have been a few frames at most. Until the first take one
  frame waits now. A mix held up for long (a PC that slept) no longer counts as a mix that takes that long: it would have queued as much sound.

## 2026-12-23: the game's thread_locals are this program's (P0122)

- As planned above. The one open question of the plan, the order of things at the end of a thread on Windows, doesn't arise: the variables
  are in the program's own TLS section, which the system frees after every callback; clang makes real TLS for Windows, so nothing is
  allocated. The slot is set in a TLS callback (.CRT$XLB), before anything else runs on a thread.
- Every thread used to leak its block (0x2100 bytes) at its end. Any PC thread can enter the game's code now without being set up.
- FS is read by those 2,542 places and nowhere else in the executable's text.

## 2026-12-23: no stand-ins, and the code is sealed

- The last 22 imports that weren't the C runtime's or retired (video out, Gnm, event queues) had no live caller left: retired. With them went
  the registry of stand-ins (HLE), the thunk of every import with its call log (`D1_TRACE`, `D1_CALL_STATS`, `D1_ABORT_ON_UNIMPL`), zeroed
  placeholders and stubs that answered 0. The executable's import table holds the PC functions' own addresses. `hle.h`, `hle_kernel.cpp` and
  `hle_gpu.cpp` are `port.h`, `engine_memory.cpp` and `presenter.cpp` now.
- The executable was mapped readable, writable and executable as a whole. Sealing it found one writer at once: the counter of the 30-a-second
  steps (P0140) lay among the hooks' code stubs and was written every tick. Data that changes has an area of its own (`near_data`):
  a write beside code that runs also makes the CPU drop what it has decoded.

## 2026-12-23: the Windows build plays, under Wine; the heap checked

- `d1-native.exe` runs from its start to the Earth patrol under Wine 9 with Mesa's lavapipe (a CPU as the GPU: about 1 frame a second in the world),
  Xvfb and PulseAudio, with the Linux `d1-backend` beside it (`backend = 127.0.0.1`). Seen to work: the start with everything installed and
  sealed, WASAPI sound, the window, raw keyboard and mouse input, walking, the F3 overlay. It is Windows code on Windows' interfaces, not Windows
  itself: no real driver, scheduler or display.
- Vulkan functions that 1.4 took over from an extension are looked up by the extension's name too, but that finds nothing unless the
  extension is enabled: `VK_KHR_push_descriptor` is, now. Without it the renderer didn't start where a layer is older than 1.4.
- Wine's raw mouse input isn't a mouse's: it reports a program's SetCursorPos and ClipCursor as motion (a program that only prints WM_INPUT shows it).
  With the game's captured cursor every burst carries some 600 counts too many. Don't measure sensitivity there; the turn was exactly 0.0099
  degrees for each count that arrived.
- A build whose malloc family has canaries around every block, a pattern in new ones, and freed ones kept, filled and looked at again ran from the start into
  the world: no write past an end, no write after a free, no double free, and nothing that depends on fresh memory being zero.
  (The engine's arenas and pools within larger blocks aren't covered by that.)

## 2026-12-23: the job system

- Eight workers: "job #0" takes only the two queues of urgent jobs, #1 to #3 the eight ordinary ones, "async_job" #0/#1 and #2/#3 two of their own each.
  So at most three ordinary jobs ran at a time, whatever the CPU. Every worker woke 1000 times a second, and every job woke all eight.
- Measured in the Earth patrol on two cores (at 0.6 frames a second, so mostly at rest): the workers slept and woke 7,900 times a second and took 8.4% of a
  core; with P0143 390 times and 3.5%. A job for a sleeping worker is done and its maker awake again in 25 us (Linux), 5 to 10 us
  while a worker is still looking. What five workers in place of three are worth in frames is not measured: two cores can't show it.
- A job gets its worker's number (+0x40 of what it is given) and tables are indexed by it. With seven workers for ordinary jobs the game crashed at
  the character screen: a view was drawn on the seventh of six graphics devices. Who uses the number: `007e3a20` (graphics devices, 6), `00232b30`
  (physics, 12), `0083c0e0` (visibility: only a mark), `000fc4e0`'s callers (physics; cloth, 16), Havok's hkThreadNumber (its job queue's list of 6, `00c3b950`).
- Two faults of the console's, both rare: B0279 (a full table is written past its end) and B0280 (a dependency lost when the other job ends
  at the wrong moment: the waiting job never runs). B0280 is the kind of hang that comes with more cores.
- The check of the shaders on the first start (for the log only) runs as a background thread: it gets the processor and the disk only when nothing
  else wants them.

## 2026-12-24: the movies play

- The game has 18 movies, CRI's .usm files (package entries of type 8, subtype 0): 14 in ps4_orbit, two in venus_activities, one each in hiveship_activities and
  mars_activities. MPEG-1 video in software (1920x1080, about 30 a second; the credits 1024x624), ADX sound (48 kHz, mostly 5.1 and a voice track for each language).
- They are played by `0033df20` / `0033d700` / `0033d2d0` (one update a frame), started by the states activity:watch_video (`007982a0`..`007987e0`)
  and character:prologue (`007a1380`..`007a1470`). `D1_LAUNCH_ACTIVITY=233` plays the opening, 234 another; both ran from start to picture here, 233
  to its end and on into the next activity.
- Checked against ffmpeg's decoding of the same file: five pictures of 233 differ by 1.4 to 1.9 of 255 on average (scaling, dithering), no
  colour shift. The sound recorded from the port matches the movie's (correlation 0.90 to 0.995 for each second looked at after the first ten), in place,
  without a gap, at its own level.
- The movie's clock is the sound's: how many samples Wwise has taken (`007bc2b0`), so the frame rate doesn't change its speed. A frame moves it
  by two pictures at most: below 15 frames a second it falls behind and the sound breaks up. That is the game's own, and only met by software rendering.
- The Windows build shows the opening under Wine too (picture looked at; its sound was not recorded).
- To hear a movie on a machine too slow for it: SDL_AUDIODRIVER=disk with SDL_DISKAUDIODELAY at a multiple of the period slows the sound, and the movie with it.
- `game_state()` knew 37 of the 38 states: the last, activity:watch_video, had no name, so Discord showed nothing during a movie. Fixed.
- Neither state's code looks at a button to skip activity:watch_video; character:prologue does (buttons 10, 11), when `0078c3a0` allows it.
- In a movie no thread of the game's waits by sleeping but its stall watchdog (BLOCK_DETECT, 200 times a second).

## 2026-12-24: Wwise's frame of 256 samples (P0144)

- Where 1024 is compiled in: 44 instructions and two floats of 25 functions (`enhanced/external_libraries/wwise/frame_size.cpp` lists them, and what else is
  1024 and stays). Four functions turn ms into frames as (ms + 20) / 21; at 256 it is ms * 3 / 16 rounded up, by the same instructions with other numbers.
- The audio thread mixes 187.5 times a second in place of 46.9. In the Earth patrol it takes 4.0% of a core (two cores, both busy drawing).
- No sound of a motion device exists on the PC (`0294d0b8` is 0), so the voices of 8 samples a frame aren't used; they are patched to 2 all the same.
- `00e9e950` puts a piece of music on the nearest frame only when it is ahead; one that is late stays where it is.

## 2026-12-25: the field of view while playing

- The camera's view angle comes from the zoom record of the unit (handle at +0x7b0 of the object at the unit's +0x68): +0x44 the angle it goes to, +0x64
  the one it comes from, +0x88 how far. `006befb0(dt, record)` works it out from `005270e0`, and runs only while a zoom is under way, so a changed
  setting showed at the next aim. `002d94f0` with the record's object doesn't make it run; the ends of `006beba0` and `006bfad0` call both.

## 2026-12-25: Wwise's Vorbis decoder, and its floating-point part on AVX2 (P0150)

- All music and speech is Wwise Vorbis. The decoder (`00f2c940`..`00f32e70`) is Tremor, the integer decoder of Xiph's, in its low-memory
  branch, with floats from the floor on: the functions match its `mdct.c`, `floor1.c` and `codebook.c` step by step, tables and all.
  `00f30690` floor1_inverse2, `00f30870` mdct_backward, `00f318c0` mdct_shift_right, `00f318f0` mdct_unroll_lap, `00f329e0`
  decode_packed_entry_number, `00f32bd0` decode_map, `00f32d00` / `00f32db0` vorbis_book_decodev(v)_add, `00f2e470` / `00f2e500`
  oggpack_look / adv, `00f31d90` the codebooks' unpacking. Residues are integers up to the floor, which makes floats of them.
- The transform works for blocks of 64 to 4096 samples; there are windows for 256 to 4096 (`018fda00`..`018ff800`). 8192 is broken (B0284).
- `enhanced/external_libraries/wwise/vorbis.cpp` does the same operations in the same order on each value, eight at a time, without
  FMA, so every output is the original's to the bit (208,000 random cases, with the console's denormals-are-zero mode and without).
  - Transform: two groups of a stage at a time; a stage's blocks go inside its twiddles; the bit reversal is no pass of its own but the
    order in which the next step reads a buffer (8 KB of stack).
  - Floor: a line's heights are a fixed-point product rather than Bresenham's error term, exact for lines up to 2048 long. A gather
    instruction was twice as slow as eight loads.
  - Codewords: the same trees, followed bit by bit as before, but a run of them without a call, stack guard or look at the bit reader for each.
- Measured outside the game (Xeon at 2.8 GHz, the least of 60 runs, two or three times over), ns a call, the original and P0150:

  | | original | P0150 |
  |---|---|---|
  | transform, 256 samples | 693 | 295 |
  | transform, 1024 | 3,290 | 1,250 |
  | transform, 2048 | 7,210 | 2,430 to 2,510 |
  | transform, 4096 | 16,200 | 5,510 |
  | overlap, 256 samples out of 2048-blocks, one channel | 567 | 106 |
  | the same, one of two channels | 567 | 195 |
  | floor, 1024 lines, 24 points | 2,425 | 600 |
  | keeping the right half, 2048 | 310 | 44 |
  | a codeword in a run (made-up books, 1.5 to 6 bits on average) | 22 to 50 | 10 to 31 |
  | a codeword alone | 13 to 25 | 9 to 21 |

- Left: a codeword still costs a step for each bit and a mispredicted branch. A table for the first 8 bits would do most in one step, but it has
  to be made and kept with each codebook (`00f31d90`). The transform is held back by shuffles; values kept in columns (eight blocks or
  groups at once) might take another third off it.
- Not tested: in the running game, with its own codebooks (the test's are random), on a real CPU of AMD's, on Windows (it compiles for it).

## 2026-12-25: a new player's way into the game: the revive, the mission, the Tower

- Three switches stood between a player and the story, each made for research and never turned round: `D1B_SCRIPTS`, `D1B_PHASE_START` and `skip_intro`
  (whose default was to skip). None is left. The opening film plays, and the game's own button skips it.
- A Guardian Rises from its start, no switches (Linux, software rendering, 30 ticks): both cinematics of 113 whole (the Ghost's search, the Fallen, the revive,
  then the Guardian's eyes), 15 minutes of the bench's time at 1 to 2 frames a second. Skipped (hold Circle): 1726, the host stops it and starts the
  next, and two seconds later the client's 891 for the first: it names its row, so it is not taken for the next one's. Then 112, `player_spawned`,
  the first objective with its waypoint, a weapon in hand (an imported character's).
- **The Tower** (activity 1): refused by matchmaking until the configuration said what a big party is (B0286). In it: walking about, the parts of it load
  (24, 0, 16), the Silver Dust kiosk opens with its goods. Buying is request 901, which the backend answers without doing anything.
  Its people are squads and nobody placed them (P0151). The client reports them there and vendors have their markers.
- `libvulkan_lvp.so+0xfda20` crashed again (its queue thread, the same call chain as on 2026-12-24), as the second cinematic faded: replaying a pushed descriptor
  set inside lavapipe.
- The reveal of the Traveler (activity 165): after its cinematics the host ends it (results and 8 in one tick), and the client launches the Tower itself
  (P0152): nothing the backend sends names the Tower. Not run yet: from A Guardian Rises' rewards screen into 165.
- The first Moon mission (174), which hung with `D1B_PHASE_START` on 2026-12-12 as region 8 never loaded, opens with its cinematic and goes on into region 8 now.

## 2026-12-26: main did not start (B0355, P0153)

- `47d4dfd9` gave the engine heap's four functions C++ (`engine_heap.cpp`). C++ in `src/` runs in the game in place of the original, so the inline
  locks that the loader points at the PC's (P0123) were no longer reached, and the C++ called `scePthreadMutexLock`, which is retired: abort at startup.
- **A function that `src/` reconstructs and that calls the console's mutexes or condition variables needs its PC version in the same commit.**
  `python3 tools/lock_sites.py --check` lists those that lack one; CI runs it. The replay tests cannot see it: they stub those calls.

## 2026-12-26: a brand-new character, from its creation

- The creation screens work with the pad's cursor (Linux, software rendering). The client then starts A Guardian Rises by itself.
- Two things stopped a new player that an imported character never met: the missing record of progression 118 (B0356, a crash as the mission loads) and
  the black screen after both opening cinematics are skipped (B0357). The skip takes two presses: the first shows the prompt.
- Changing gear, buying and dismantling did nothing (P0154).
- Nine replay tests had no `__main__` part, and `run.py` ran the files: they did nothing and passed. It calls each one's `main` now; all nine pass.
- **The whole way**, one new Titan: creation, both cinematics, awake with the Ghost, the walk into the Wall in the Ghost's light, "Grab the rifle" with empty
  hands (it shows 0 rounds for some seconds, then 25 / 134, as on a PS4). The fights were not played: `D1B_COMPLETE_AFTER` ended the mission. Then the
  rewards screen, whose Continue is a hold of some 4 seconds, the reveal (165), started by the client, and from it the Tower.
- **The Tower:** the Postmaster's screen, Banshee-44 at his counter (□ held) and his whole stock. A Duke Mk. 21 bought for 150 Glimmer. On the character
  screen a pair of boots put on and another dismantled, for its 3 Legendary Marks.
- The new character had no body (B0358) and no stats (B0359).
- Bench: the live pad (`D1_PAD_FILE`) drives the creation screens; a program that reads the player's place from memory walks recorded routes.

## 2026-12-27: using items (P0215)

- `0x192` for an item without an instance uses it: syntheses, packages, consumables. In patrol 93 a Heavy Ammo Synthesis took the heavy weapon from 0 to 87
  rounds, one was gone from the stack, and the menu showed the five minutes. Before the loadout carried the effect (member 7) the menu was right and no
  ammo came. Engrams are decoded by the tests, not yet in the game.
- **Seen once each, cause not found:**
  - A Guardian died some 14 s after appearing in patrol 93 ("Misadventure"), at 12 fps with drawing off. The two starts after it were fine.
  - The game stopped in lavapipe's queue thread, letting go of an object through a pointer that was not one (`libvulkan_lvp.so+0xfda20`, address `0xcaf0dee8`),
    as drawing was switched back on by the test layer that swallows draws. It may be the layer, or something destroyed while the GPU still used it. A run with the
    Vulkan validation layer would tell.
- A Guardian Rises was fought through from the rifle to the results screen (mission-scripts.md), and one soft lock fixed on the way (B0363).
- Bench: a Vulkan layer that swallows draws lets the software-rendered game run at 12 fps instead of 0.8, so ten-second effects and fights can be tested.

## 2026-12-27: the first logs of the current build from a PC with a GPU (Intel Arc)

- **Silent exits** (B0364): the shader check, see native-shaders.md. It runs only when asked for now.
- **A black screen for good after the opening film** (B0365): the host waited for a second report of the player's bundle. The bit it stood in for is
  the bundle's own, +0x9 of its first block; Xbox captures had shown "a second report with one bit changed" (D1 Reimagined, COVERAGE.md).
- **Hitches of 50 to 270 ms every ten seconds** while pipelines were being built: `vkGetPipelineCacheData` copied the driver's cache (243 to 285 MiB) in
  the frame, under the renderer's lock. All 15 of the first log's frames with a present over 50 ms are its cache saves. It runs on the writer's thread now.
- **30 to 45 ms frames for the first 143 s**: 33,589 shaders compiled at the game's own priority on four threads. They run at the lowest now.
- **The statistics' draw times were wrong** since 1c6abb9c: one draw in 64 was timed and multiplied by 64, but always a list's first, the dearest. The
  first log says 80 us a state binding where the engine-side timer has 5 us for the whole draw. The draw timed is a random one now.
- In the world: 366 draws a frame, 3 ms of recording, 50 to 68 fps with the check running and 115 to 117 without it (1920x1080, a black scene).
- **The text drawn as boxes** (B0366): every string whole or not at all, and only the class name right. In a frame of ours that string is the one
  pushed with pixel constant 13, the atlas's size; the later ones push their colour alone. Each push names every constant the pipeline reads now.
  Confirmed on the Arc; software rendering never showed it.
- **Models and textures flicker there** (B0368, open). The owner saw the same after being asked to turn the late latch off (the log does not say how it was set). The newest validation layers run here, unlike 1.3.275: Ubuntu's
  1.4.321 package unpacked beside the system's (`VK_LAYER_PATH`, `LD_LIBRARY_PATH`) finds no synchronization hazard on the character screen.
  The Arc fixes of October (exact arithmetic, invariant positions, no comparison samplers) are all still in the shaders. New since then:
  the constant memory read in place. It was imported as the first coherent memory type, 1 there, not by the choice the other
  allocations use; a host-cached one is preferred now, and the log lists every type and the one taken. Not confirmed on the Arc.

## 2026-12-27: D1 Reimagined's newer scripts (P0216)

- 271 commits of theirs since our copy of 2026-12-23. Their mission scripts run here with the commands listed in mission-scripts.md; the raids stay on the older files.
- Doors, bridges and lifts that content makes (row kind 22) are moved for the first time. Layout and stamps read in the client (`004040f0`, `005d3eb0`).

## 2026-12-27: the renderer in files by job

- `nrender.cpp` (5,598 lines) and `engine_textures.inc` are 18 files in `native/gfx/renderer/`, `native_gfx.cpp` (1,373) 7 in
  `native/src/device/` (native-renderer-design.md, "The files"), where a second layer that only passed calls on is gone. Moved
  by whole functions; the lines compared before and after: none lost.
- The last console image descriptor left the renderer: a texture's header is read once as it loads (`assets/texture_asset`). Against the code it
  replaces, 3.2 million layouts from random headers and mip changes: no difference, but for textures of no size, now refused.
- Every barrier between passes, copies and the engine's waits is decided in one class with a test (`backend/render_sync`). In Earth patrol the
  same shares as before: 79% of the engine's waits done at their pass's end, 13% with nothing to wait for, 0.478 attachments ordered per pass.
- Compiled apart, a draw took a fifth longer (about 560 ns against 470, a driver that takes no time). Compiled as one, with a draw's path in one
  file and nothing allocated at a pass's end, old and new are level (alternated: 603, 532 ns before; 564 and the last run's after). Runs vary by 10%.

## 2026-12-27: video memory, and frames in the window's own images

- In Earth patrol 1,692 textures are streamed and 353 have their sharpest mip; the engine let about 40 go in the whole start
  (640x360). So keeping those is worth 8 MiB there, not much. The other 1,300 images held room for a mip that never came:
  without it, image memory is 854 MiB in 6 blocks, against about 1.76 GiB.
- With a limit it can't meet (`D1_NG_VRAM_MB=4300`; the software driver counts the whole process), 1,003 textures were made
  smaller while the world loaded, and the frame in the world is whole.
- The engine measured whether to show 30 or 60 frames a second on the console's display. Only our log read it.

## 2026-12-27: how long a frame takes with more cores than two

Every job of 1,200 frames was recorded for once (Earth patrol, a GPU and driver that take no time, a 2.3 GHz server core;
the recorder is not in the repo): who made it, what it waited for, its CPU time. The frames were then played again on paper
with more workers. A frame is 230 jobs and 10 to 12 ms of CPU time.

| workers | a frame, ms |
|---|---|
| 5 (what the game has on 8 cores) | 3.2 to 3.8 |
| 7 | 2.7 to 3.3 |
| no limit | 1.8 to 2.2 |

- So the game's own work allows some 260 to 310 frames a second on 8 such cores, without what a real driver takes and
  without waits for locks. A PC far below that is held up elsewhere: its GPU, the driver, or what this leaves out.
- What the shortest frame is made of: six jobs that draw the final picture, one after another in the same context (`00806ee0`,
  `f00`, `f30`, `f60`, `f90`, `fc0`: 1.1 ms of the 1.8). The world's own drawing (`00810660`, 4 ms of CPU time) spreads well.
- The rest of the CPU time is flat: the largest of the original functions (`tfx_vm_execute`) is 1.6% of it, and four fifths of
  what they take is in 397 of them.
- The late latch's own arithmetic, four components at a time: 0.23 to 0.12 ms of CPU time a frame (one run each). The frame's
  start clears 15 blocks in place of 20 (P0220). Together about 1%; the frame time's own spread between runs (3%) hides it.

## 2026-12-27: what the GPU does in a frame

One frame of Earth patrol, 8,600 draws: the pixels each draw shades (queries), times its shader's instructions as Mesa's compilers
for Intel Arc and Radeon count them. Counted at 640x360 and scaled to 1080p. No real card was used: how much time it saves is not known.

| | Arc (dg2) | Radeon (navi31) |
|---|---|---|
| before | 12.2 G instructions | 13.9 G |
| shorter shaders (native-shaders.md) | 8.9 G | 10.6 G |
| and the cascades' depth bounds | 8.1 G (-34%) | 9.7 G (-30%) |

- **The shadow cascades** covered the screen three times, now 0.78 times. The nearest is drawn first, the others where it ends; the
  engine gives each the depths it is for (`00830d10`), as the console's depth bounds test. The Vulkan renderer ignored it. No picture
  showed it: what was drawn too much was drawn over, or blended with a weight of 0.
- What is left, largest first: ambient occlusion at full size (18%), surfaces blended into the light (17%), the G-buffer (15%), the final
  filter (12%). These are the game's own; making them cheaper changes the picture.
- The software renderer's count of shaded pixels is from before the depth and stencil tests; an occlusion query is needed beside it.

## 2026-12-27: the six jobs of the final picture

Can they run beside each other? Not as they are: each makes render targets and constant blocks the next one uses and frees, on one
context (`DAT_026e4410`, `026ee6a0`); they would have to be rewritten. What was done instead, profiled in Earth patrol with a GPU and
driver that take no time (2.3 GHz server core, microseconds a frame, one run each, runs vary by some 5%):

| | 00806ee0 | f00 | f30 | f60 | f90 | fc0 | all |
|---|---|---|---|---|---|---|---|
| before | 175 | 291 | 284 | 273 | 279 | 158 | 1460 |
| after | 179 | 210 | 219 | 240 | 208 | 148 | 1204 |

- **The scene's depths** (stage 12) are drawn by the engine's own drawing jobs (`00810660`), as its colours are (P0222). A table at
  `018de8f0` says which stages are: the console had 0 to 4, 6 and 7. Tried: 5, 8 to 11, 14 and 15 gain nothing, and all of 5 and 8 to 17 together made
  f60 half as long again. 13, 16 and 17 were not tried alone.
- Letting go of a render target told the native context every one of the 224 texture and sampler slots again; now those it was in.
- A lock nobody else holds is taken without reading the clock twice.

## 2026-12-28: constants in ordinary descriptor sets (B0368)

- The Arc PC flickers with each of the eight tests, and with the constants' memory imported as a host-cached type. What none of them replaced
  is how a draw names its constants: `vkCmdPushDescriptorSet`, 32 uniform buffers, since 2026-12-13. B0366 (text boxes gone) was that
  driver losing part of a push, and lavapipe crashed twice while replaying one. Now each change of constants takes a set and binds it.
- A store per submission slot, never given back, ran lavapipe out of memory mappings in Earth patrol (one per set, 65,530 a process): each slot
  kept as many as its busiest list ever took. One store for all, in blocks of 64, returned when the GPU is done.
- Cost, Earth patrol with a GPU and driver that take no time, 40 s each, twice: 5.60 and 5.47 ms a frame before, 5.81 and 5.72 after (about 0.2 more, runs vary by some 5%).

## 2026-12-28: the constants' memory is the driver's (P0225), and exact floats (B0371)

- Who reads the constants on the CPU, by page traps in Earth patrol for a minute with a GPU that does nothing: before, about 114,000 reads to
  some 1.4 million writes, nearly all in the late latch, which looked at what the program had just written; the engine's
  expression machine 238. Now 408, all two floats of `own_pixel_slot`. So write-combined memory is right for it, and a
  high address is too: nothing kept 40 bits of it.
- `VK_EXT_external_memory_host` and push descriptors are gone from the program: the late latch has a set for each scene slot, the shader check one set.
- The laptop logs of 2026-12-27 name seven of the shaders that differ on the Arc (B0364). All seven match on lavapipe. The programs did not
  ask for exact infinities and NaN; now they do. Folding `OpIsNan` and `OpIsInf` to false and the compares to their unordered
  forms, as a driver might, changed neither those seven nor the look of Earth patrol here, so that is not shown to be the flicker.
- Timed with a GPU that takes no time, the same machine and hour, alternating: 7.7 to 8.4 ms a frame before the descriptor sets (`81b828ce`), 8.6 to 9.3 with all of
  this. By function, 2.1 ms of processor time (all threads) of that is lavapipe writing the sets, which the stand-in skips for pushes and not for sets: not a
  measure of a real driver. The late latch and stage_bind cost 0.05 ms more.
