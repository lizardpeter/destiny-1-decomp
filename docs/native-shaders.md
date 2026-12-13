# Native shaders (ahead-of-time recompilation)

The project owner chose option A for shaders (docs/native-port-plan.md, Next steps 2). The game's
shaders exist only as compiled GCN programs inside its packages. Each one is recompiled once, ahead of
time, into a native shader: structured SPIR-V that reads like a shader written for Vulkan. It is checked
against the original and stored as a build artifact. Nothing translates shaders at runtime. The runtime
translator (`native/gfx/translate.cpp`) emulates GCN instruction by instruction, and it is replaced, not
improved.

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

What this means for the recompiler:

- **Control flow is all structured.** Every graph is reducible, and the largest has about 20 blocks.
  Scalar branches (`s_cbranch_scc*`, `vccz`) become SPIR-V selections and loops. No dispatch loop is
  needed anywhere.
- **Divergence comes from a handful of compiler idioms**, which the recompiler turns back into structured
  code:
  - The whole-quad prologue (`s_mov_b64 sX, exec; s_wqm_b64 exec, exec`) and the restore at the end:
    Vulkan fragment shaders already run helper invocations for derivatives, so this pair simply goes away.
  - `s_and_saveexec_b64` / `s_andn2_b64 exec` / restore: a per-lane `if` / `else`. The
    `s_cbranch_execz` that skips an empty region goes with it.
  - `s_and_b64 exec, exec, cond`: lanes discarded, which becomes demote-to-helper (alpha test).
  - The remaining 212 pixel programs with other exec writes need a look before the recompiler covers
    them.
- **Values that are uniform in GCN stay uniform.** SGPRs become ordinary SSA values; no register is a
  private variable that the driver must keep alive across a loop.
- **Constants become real uniform blocks.** 94% of pixel-shader constant reads (86% of vertex) use a fixed
  offset, so each constant-buffer slot the shader reads becomes a uniform block whose members it reads at
  those offsets. Register-offset reads index an array in the same block.
- **Textures and samplers** are bound per draw at the shader's own slots. No lookup through a shared
  storage buffer on every access.

## Checked against the original

Each recompiled shader is compared with the original program on the same inputs: the same constants,
textures and interpolants, evaluated by the GCN semantics the decoder already models and by the native
shader. The comparison runs over each shader's own input space, like the replay tests for CPU functions.
A shader that does not match is not shipped; it stays a listed blocker, not a fallback.

## Binding model (with "Draws recorded at the call")

A recompiled shader declares exactly what it reads:

- its constant-buffer slots, as uniform blocks;
- its texture and sampler slots;
- its vertex attributes, from the fetch shader.

The engine's own setters (`set_cbs`, the texture and sampler setters, the vertex declaration) bind those
on the device context as Vulkan descriptors. This replaces the current per-draw table in the ring
(`table_off_` in the push constants) and the bindless arrays indexed from it.

## Order

1. Done: the survey (this page).
2. Control flow: the structuriser over the block graph (selections, loops, the exec idioms), emitting
   SPIR-V; then the comparison harness.
3. Constants and resources as declared bindings; the renderer binds them from the context's state.
4. Every pixel and vertex program recompiled, compared and stored. Then the translator and its cache
   go.
