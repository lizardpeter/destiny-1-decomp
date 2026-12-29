# Native shaders (ahead-of-time recompilation)

The project owner chose option A for shaders (docs/native-port-plan.md, Next steps 2). The game's
shaders exist only as compiled GCN programs inside its packages. Each one is recompiled once, ahead of
time, into a native shader: structured SPIR-V that reads like a shader written for Vulkan. It is checked
against the original and stored as a build artifact. Nothing translates shaders at runtime.

Status: the recompiler (`native/gfx/recompile.cpp`) has replaced the old translator, which emulated GCN
instruction by instruction inside a dispatch loop. Every program in the game recompiles, passes the
SPIR-V validator and, where the check can run it, matches the original (below). Still to do: declared
bindings (step 3: constant buffers done, textures next). The converted shaders are stored (step 4): all of them
are made at the first start, before the game runs, and none while it is played.

## What the corpus looks like

`d1-shadertool survey <dir>` reads every distinct program from a `D1_PKG_SCAN_DUMP` folder. Shader bytes
are game data, so the folder stays outside the repository. Patch 01.33, 408 packages:

| | pixel (kind 8) | vertex (kind 9) |
|---|---|---|
| distinct programs | 18,285 | 8,078 |
| mean length | 182 instructions | 191 instructions |
| decode cleanly | all | all |
| branch | 5,508 (238 with a loop) | 164 (no loops) |
| irreducible control flow | none | none |
| largest | 20 blocks | 21 blocks |
| whole-quad prologue | 17,615 | none |
| if/else exec regions | 4,022 (max depth 4) | 715 (max depth 4) |
| lanes discarded (`s_and_b64 exec, exec, ...`) | 1,602 | none |
| other exec writes | 212 | 1 |
| constant reads at a fixed offset | 185,235 | 96,016 |
| constant reads at a register offset | 3,172 | 14,927 |

The other kinds the packages hold (2, 3, 11, 12, 18) are compute and other programs; they come later.

What this means for the recompiler, and what it does:

- **Every branch is uniform.** A GCN wave has one program counter, so `s_cbranch_scc*`, `vccz`/`vccnz`
  and `execz`/`execnz` are decisions of the whole wave. They become SPIR-V selections and loops whose
  conditions are subgroup-uniform: a scalar condition directly, a lane mask through
  `OpGroupNonUniformAny`. Every graph is reducible and small, so the structure follows the graph: a
  selection's merge is its immediate post-dominator (inside its loop), a loop is a natural loop with
  one exit. No program needs a dispatch loop, a multi-exit loop or code that does not structure.
- **Divergence is EXEC, and EXEC is data.** Lane masks (EXEC, VCC, compare results) are this lane's bit.
  The vector instructions between two EXEC changes are one per-lane `if (exec)`. A dataflow pass over
  the graph knows where EXEC is every lane, and there the `if` is not emitted. That covers the
  whole-quad prologue (`s_mov_b64 sX, exec; s_wqm_b64 exec, exec`), whose WQM of an all-lanes EXEC is
  folded, and every restore of a saved all-lanes copy. In the corpus that is most of every program.
- **The compiler idioms fall out of that model.** `s_and_saveexec_b64` / `s_andn2_b64 exec` / restore
  become `if (c) {...}` and `if (!c) {...}` runs. The `s_cbranch_execz` around them stays as a uniform
  `if (any(exec))`, because scalar instructions inside it run only when some lane is active, as on the
  hardware. Discarded lanes (`s_andn2_b64 live, live, kill` then `s_and_b64 exec, exec, live`) are lanes
  whose EXEC bit is 0, and the last export demotes every lane outside EXEC.
- **Cross-lane operations run in uniform control flow.** Implicit-derivative sampling, `image_get_lod`,
  `ds_swizzle` and `v_readfirstlane` read other lanes of the quad or wave, active or not, as GCN does.
  They are emitted outside the per-lane `if`s and write their vector results through a select on
  EXEC. A scalar instruction that a run does not depend on moves ahead of the run's `if`, so a run is
  not split by it.
- **Registers are function-local variables.** Drivers turn them into SSA values, so a scalar register
  holding a uniform value stays uniform. The old translator kept every register as a module-global
  variable.
- **Instruction semantics** are the hardware's, checked one by one (below): every program runs with
  `FLOAT_MODE` 0xC0 (fp32 denormals flushed, as both lavapipe's default and the check's interpreter
  do). `v_cvt_pkrtz_f16_f32` rounds toward zero, so a finite value past the half range becomes
  +-65504; the recompiler clamps values (infinities too) to that and then packs to nearest, at most one half ulp
  from the hardware in range. An export of what it packed takes the clamped values themselves: the target rounds. (Building the rounded-toward-zero half from the float's bits was exact,
  and cost about 50 integer operations per export: not worth a difference no output can show.)
- **What a packed export holds** is not in the export instruction: its compressed bit says only that two channels share a
  register. The packing is the shader's own export format (`SPI_SHADER_COL_FORMAT`, 4 bits a target, at `+0x14` of the pixel
  shader's register block): 4 half floats, 5 unsigned and 6 signed 16-bit fixed point. The recompiler and the checker take it
  from there (`ShaderDesc::col_format`; B0376: all were read as half floats, and 0.5 as `0x8000` came out as -0).
  Declaring the denormal mode in the shader (`DenormFlushToZero`) is still to do, where a device
  offers it; lavapipe does not.

Per pixel program, averaged over all 18,285 (old translator, then recompiler): SPIR-V 9,972 words, then
7,122; `OpSelect` 147.7, then 30.8 (what is left is the instructions' own selects: legacy multiplies,
`v_cndmask`, the half clamp below); module-global variables 48, then 0. In branching programs: 0.33 loops
(the dispatch loop), then 0.05 (the game's own loops).

Still to come in the structure: an `execz` skip around a region with no scalar work can go (it only
skips work, which drivers do themselves), and the discard idiom can demote at the kill instead of at
the export.

## Checked against the original

`d1-shadertool check <corpus> [pixel|vertex|all|branchy] [n]` compares every program with its recompiled
shader (`native/gfx/check/shader_check.cpp`). The tool also builds for Windows (one self-contained exe), so
the same check runs on any GPU:

- **The original** runs in a GCN interpreter (`native/gfx/check/gcn_interp.cpp`), written from AMD's Sea
  Islands ISA and sharing no code with the recompiler's lowering: 64 lanes, one program counter, real
  EXEC/VCC masks, compares writing 0 for inactive lanes. Its descriptors are built in simulated memory
  as the shader object's usage slots place them (T#, S#, V#, resource tables, extended user data) and
  decoded by the interpreter.
- **The recompiled shader** runs on the Vulkan device, bound as the renderer binds it (constant buffers
  as uniform buffers, bindless arrays, push constants), drawing a 16 x 16 target: four 8 x 8
  waves.
- **Vertex programs**: one wave of 64 vertices. Each attribute the fetch shader loads gets random values
  (dyadic floats, small integers for integer formats): the interpreter's fetch call (`s_swappc`) puts them
  in the VGPRs the fetch shader would, and the device reads them as Vulkan vertex inputs (one 32-bit
  RGBA binding per attribute). A geometry shader taking points writes each vertex's position and
  parameters to a buffer. Every vertex's position and exported parameters must agree, and the device
  must export the same parameters. The interpreter runs the wave with 64 lanes; the recompiled vertex
  shader runs each vertex as a wave of one lane (recompile.cpp, "one_lane"): the check is also the
  evidence for that.
- **The same inputs** go to both: random constants (floats, and small integers), RGBA32F textures with
  one level sampled nearest with wrapping, interpolants that are dyadic linear functions of the pixel
  (exact in float on both sides), front-facing on one set of inputs and back-facing on the next. Every
  pixel's outputs and whether it was discarded must agree.
- **What the hardware leaves open is not compared.** Before comparing, the interpreter runs twice more
  with every transcendental result (`v_exp`, `v_log`, `v_rcp`, `v_rsq`, `v_sqrt`, `v_sin`, `v_cos`)
  moved by the error Vulkan allows a driver, and once with fp32 denormals kept instead of flushed (the
  game's programs flush them; Vulkan leaves it to the device unless a shader asks, and not every device
  can). A pixel or vertex output whose result moves is precision-limited (a noise hash of a `log2`, an
  alpha test right at its threshold) and is counted, not compared. A vertex that reads a buffer past its
  range (an index computed from random data) is not compared either: the hardware returns 0, a Vulkan
  read there is only bounded. Constant buffers are V#s with stride 16 and the size in elements, as the
  engine's. The level of
  detail of `image_get_lod` is the spec's isotropic formula on both sides (lavapipe with
  `GALLIVM_PERF=no_rho_approx`).

Results (lavapipe, three sets of inputs per program, all 18,285 pixel programs): **18,226 checked, all
match**; 13,680,218 pixels compared, 306,854 (2.2%) not compared because they depend on transcendental
precision. Not checked (59): 16 where every pixel depends on transcendental precision, 33 that read a
constant past the end of its buffer with the random inputs (the hardware returns 0 there; the ring the
shader reads has no bound), 2 whose loop does not end with random constants, and 8 the recompiler
reports (LDS reads, `v_movrels`, a buffer store, an unresolved constant buffer).

The check can fail: with every per-lane `if` made unconditional (vector work done in lanes EXEC has
switched off), 106 of the first 298 branching programs differ.

What a GPU without the console's instructions pays most for is written shorter in pixel programs: `v_mad` is one `Fma`
where the program neither discards nor writes depth (the console rounds twice: the last bit differs on a card that fuses);
a legacy multiply (0 * infinity = 0) is a plain one where an operand cannot be infinite (the same register twice, or what
`v_rsq_clamp` wrote in the block); `v_cvt_i32_f32` is the GPU's own. Instructions times pixels of one Cosmodrome frame,
compiled by Mesa's drivers: 27% fewer on Intel Arc, 24% on Radeon.

Infinities, NaN and signed zeros mean what they do on the console: every program asks for it (`SignedZeroInfNanPreserve`;
`-Gis` where DXC compiles the DX12 ones). Without that a driver may assume there are none, and drop the very tests
below for them (B0371). The log says if a driver has no such mode.

What the check found, all fixed:

- **Constants at literal offsets were read from garbage.** `s_buffer_load` / `s_load` with an offset
  past 1 KiB carry it as a literal. The decoder stored the literal over the "literal" marker, so the
  lowering read a register numbered by the offset. 6,831 of the 26,363 programs (26%) have such a read.
  The old translator had this error too.
- **Half overflow became infinity.** `v_cvt_pkrtz_f16_f32` rounds toward zero, so a finite value
  beyond the half range becomes +-65504; packing to nearest made it infinity, which an HDR target
  turns into NaN artefacts. The old translator had this too.
- In the game (Earth patrol on lavapipe), the structure alone gave the translator's frame, apart from
  animation. With the two fixes the first world frame is darker and lower in contrast (mean 97
  against 145): post-processing constants past 1 KiB are now read as the hardware reads them. To be
  compared on a real GPU.
- **The check's own setup** (fixed in the harness, not the recompiler): denormal constants where every
  program flushes fp32 denormals; the triangle's facing; the level-of-detail approximation.

Vertex programs (lavapipe, two sets of inputs each, all 8,078): **7,807 checked, all match**; 943,150
vertices compared, 88,274 not compared (precision, or a read past a buffer). Not checked (271): 251 where
every vertex depends on precision, 20 the recompiler reports (LDS reads). The check can fail: with
`v_mac_f32` computing `a * a + d` instead of `a * b + d`, 174 of the first 177 differ.

Pixel programs with the current rules (two sets of inputs, denormal-kept runs added): 18,097 checked,
18,096 match; the one difference is a single pixel of `k8_abe46527d8c0751d`, 2.8125 against 2.81826, at a
`v_cvt_i32` after an `rcp`/`sqrt` chain (a precision edge the nudged runs do not reach).

What the vertex check found, fixed in the recompiler:

- **`v_fract_f32` turned NaN into 0.99999994.** It was `min(fract(x), 0x3F7FFFFF)` with the NaN-ignoring
  minimum; the hardware returns NaN for NaN (and for an infinity). Now `x - floor(x)`, clamped below 1.0
  only when it is a number.
- **`v_rsq_clamp_f32` turned NaN into -FLT_MAX.** The clamp only replaces an infinity (by the largest
  float of its sign); NaN stays NaN.
- A random index read past a buffer was a "problem" of the interpreter; it now returns 0 there, as the
  hardware does, and the vertex is not compared.

Not covered yet: helper lanes at a primitive's edge (the target is fully covered), texture types other
than 2D (the stored programs do not say what the engine binds; both sides assume 2D), and vertex programs
with more than 16 attributes.

A shader that does not match is not shipped; it stays a listed blocker, not a fallback.

### Checked on the player's GPU

The check is part of d1-native (`native/gfx/check/`, in the `d1_gfx` library) and runs only when asked for:
`D1_NG_SHADER_CHECK=1`. After the first-launch precompile, a background thread then reads every program from
the packages again and checks it on a Vulkan device of its own (one set of inputs each), once per recompiler
build and GPU driver (marker `checked` in the shader cache folder). The log gets a progress line every 2,000
programs, each program that differs (the first 20) and a summary; `shader-check.txt` in the shader cache
folder lists every difference and why programs were not checked. The same check runs standalone as
`d1-shadertool check`.

It ran on every player's first launch until 2026-12-27 (B0364). On an Intel Arc the game then died twice,
without a word in the log, some seconds after the check had passed the same program (package 370, entry 508):
a program that does not end with the check's random inputs makes the driver reset the GPU, and the check
ended the whole process when its GPU work failed. It also began again at every launch. A program that never
finishes now ends the check, named in the log, and nothing else; the reset itself still reaches the game's
own device, so the check is not for a session one means to play.

Of about 3,500 programs checked there before that, eight differed: two only in the last bits, one on a NaN,
one vertex program wholly (package 370, entry 508) and four pixel programs that discard pixels the original
draws (their hashes and first differences are in the log of that day). Not explained: since B0371 programs ask for exact
infinities and NaN (one of the eight had 0 where a NaN belongs); the check has not run there since.

Measured in the game on lavapipe (character screen, one set of inputs per program): every one of the
26,765 programs in the packages read, 25,497 checked, all match (vertex 7,554, pixel 17,943), 1,268
not checked (1,200 where every output depends on precision, 36 constant reads past a buffer with the
random inputs, 27 the recompiler reports, 3 loops that do not end with random constants); 1,350 s
alongside the game on two cores.

## Programs of our own

Some of the game's programs cost the GPU far more than the picture they give needs, and no translation changes that. For
these there is a program written for a PC's GPU (`native/gfx/own/*.frag`), which `recompile()` gives in place of the
game's by a hash of its code (`own_programs.cpp`). Vulkan and DX12 both start from that result, so both get them, and
`d1-shadertool check` compares them with the original like any translated program.

| Program | Share of the frame's pixel work (instructions) | Size, translated -> ours (SPIR-V words) | What costs less |
|---|---|---|---|
| ambient occlusion | 18% | 21,424 -> 2,808 | nothing is worked out where the effect has faded out (the sky); the rest four depths at a time |
| edge smoothing and film grain (the last filter) | 12% | 13,831 -> 4,450 | each pixel stops when it is done, where the console's runs 64 until the last is; no emulated execution mask |

Checked with 200 sets of inputs each: every pixel compared agrees. The size is not the time: what they save has not been
measured on a GPU yet (`D1_NG_GPU_TIMING=1` shows it per pass).

## Binding model

A recompiled shader declares exactly what it reads:

- **Reads past a buffer return 0, as on GCN.** A GCN buffer load is bounds-checked against its V# and returns
  0 past the end; some of the game's shaders read past a constant buffer (36 programs with the check's
  random inputs). Vulkan's `robustBufferAccess` alone lets such a read return any data inside the
  VkBuffer, and the constant buffers are ranges of one buffer over the game's constant memory, so a GPU
  that does so (Intel and NVIDIA may; lavapipe returns 0) reads the neighbouring constants, which change
  every frame. The renderer requires `VK_EXT_robustness2` and enables `robustBufferAccess2` (reads past
  the bound range return 0; the log names the GPU's range alignment) and `robustImageAccess2` where
  available.
- **Constant buffers (done):** each API slot it reads is its own uniform buffer (set 1, binding slot for
  the vertex stage, 16 + slot for the pixel stage; an array of `uvec4`, std140 layout, dword i
  being element i / 4, component i % 4; at most 64 KiB). A
  read at an immediate or literal offset (99.9% of scalar constant reads in the corpus) indexes it with a
  constant, so the driver sees a fixed offset: on NVIDIA, an operand from the constant cache. The
  renderer writes a descriptor set with all of them when one changes (`backend/constant_sets.h`; pushed with
  the draw until 2026-12-28, B0368), each the range the engine bound, read in place: the engine allocates its
  constants aligned for the GPU.
  The slots share one block type, decorated once: SPIR-V array types are de-duplicated, and declaring
  the block per slot gave a shader reading two slots a doubled `ArrayStride`, invalid SPIR-V that the
  validation layer caught in the game (the corpus's shaders read one slot each).
- **Texture and sampler slots (done in part):** their bindless indices come from the push constants
  (128 bytes: 16 words per stage), set with the draw. Still to do: the bindless arrays go, and a draw's
  textures become descriptors of their own, from the engine's texture setters.
- **Vertex attributes:** from the fetch shader, as Vulkan vertex input (as before).
- **Attachments read at the own pixel (local reads):** a texture slot every read of which is at the
  fragment's own pixel (`Result::own_pixel_mask`, proven from the coordinate registers' last writes:
  the position input times two constants from a constant buffer, or the position input converted to
  integers, with no branch landing between, no loop around the read and no EXEC change) can be
  translated as an input attachment instead (`tex_kind` 3 + j: set 2, binding j, `InputAttachmentIndex`
  j, read with `OpImageRead` of a subpass image). The renderer chooses it for a slot that samples the
  colour attachment j the draw writes, after checking the constants (docs/native-renderer-design.md).
  The proof is in the shader library with the rest of the result.

The per-draw table in the ring (an offset in the push constants, then a dependent load per constant and
per texture) is gone, and so is the shaders' storage-buffer view of the ring and of constant memory.
Average pixel program: 7,122 SPIR-V words before, 6,580 after.

Checked: all 18,285 pixel programs recompiled, validated and checked with the new interface (two sets of
inputs each): 18,194 of 18,195 checked match; the other differs in one pixel of 512, at a float-to-integer
conversion after a chain of approximate reciprocals and a square root (precision, not binding: a wrong
constant binding changes every pixel).

## What a program reads

A GCN program does not declare its textures' shapes, their number formats or its vertex inputs' formats: on
the console they were in the descriptors a draw bound. They follow from the code, so a shader is converted
before any draw (`Result::tex_shapes`, `tex_formats`, `uint_reads`, `sint_reads`; recompile.cpp
`texture_shape`, `texture_format`, `input_format`):

- **Cube**: the read's last coordinate is the face, `V_CUBEID_F32`'s result, directly or through copies. The
  programs do not set the declared-array bit for a cube.
- **3D**: the instruction is the same as a 2D read's; the address has one VGPR more. A value computed there
  that no other instruction reads was made for this read. Where two reads share it, both are converted
  both ways (one of them is the 3D one).
- **Integer texture**: a loaded value that goes straight into `V_CVT_F32_U32` / `V_CVT_F32_I32`.
- **Integer vertex input**: its first use converts it, shifts it or multiplies it as an integer.
- **Read in place**: a slot read only at the fragment's own pixel is also converted as an input attachment
  (attachment 1, the only one seen).

Checked against what the engine bound in Earth patrol (1,520 recorded pipelines, 596 programs): 5,536 of 5,536
texture slots and 6,945 of 6,945 vertex inputs right. Over the corpus, texture slots: 86,702 2D,
96 3D, 3,025 cube; 49 of them integers. Every program passes the validation layer in the variant it is converted
for (`D1_VK_VALIDATION=1 d1-shadertool recompile <dir>`). What the behaviour check (above) runs is still the 2D,
float variant.
`shader-library-test` has a hand-encoded program for each rule.

## Order

1. Done: the survey (this page).
2. Done: the recompiler's structure (selections, loops, EXEC as per-lane `if`s) and the check against
   the original. The translator is gone.
3. Constants and resources as declared bindings. Done: constant buffers as uniform buffers, texture and
   sampler indices in push constants. Next: textures as descriptors of their own, bound from the
   engine's setters, with "Draws recorded at the call".
4. Done: every pixel and vertex program recompiled and stored before the game runs (the shader library,
   docs/native-renderer-design.md); the check runs once per GPU and driver.
