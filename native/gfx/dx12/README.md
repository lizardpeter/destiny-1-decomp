# Direct3D 12 backend in development

This is a standalone Windows renderer test. The game still uses Vulkan.
There is no DX12 game launch option yet.

The offline compiler takes the game recompiler's intermediate SPIR-V in memory,
emits HLSL with SPIRV-Cross and builds shader model 6.0 DXIL with DXC. The
Windows device uses only DXIL, D3D12 and DXGI. No Vulkan device, loader, shared
surface or Vulkan shader runtime is involved.

Run the **Independent DX12** workflow or use Linux with absolute paths to the
tool versions in that workflow, DXC on PATH and LLVM_MINGW and SPIRV_CROSS set.
From the checkout root run `bash native/gfx/dx12/build-test.sh`. Copy
`build/dx12/dx12.exe` and the adjacent `shaders.d1dx` package together to Windows.
From that directory run `.\dx12.exe` on hardware or `.\dx12.exe --warp`
on software. The test uses a hidden window. It checks the clear and center
pixels after drawing indexed and textured geometry, before and after resize.
It uses synthetic gfx7 shaders and no game files.

## Material binding

The test uses the engine shader registry on both sides of the package.
The offline build converts synthetic shader assets with the normal package
scanner's variant generation. Windows registers those assets independently.
During preparation, `Pipelines::prepare` resolves each shader's content key,
matches fetch attributes to layout elements, and creates the D3D12 pipeline.
The pipeline cache uses generation-qualified engine shader IDs, a layout ID
and immutable fixed state. Stencil references remain dynamic.

Enhanced shader, layout, viewport, constant allocation and draw calls link
directly to the DX12 context. Draws use the prepared pipeline and check the
required shader bindings. Missing variants and resources are errors. No draw
opens files or compiles shaders. The host tests cover the binary package,
stage validation, shader ID reuse, descriptor slots and cache keys. The
Windows test checks indexed and textured draws, 16-bit to 32-bit index
buffer replacement, stencil and depth rejection and resizing.

## Parallel command recording

Call `begin` on the submission thread for clears and uploads, then
`start_lists(n)` before dispatching jobs. Each of up to 32 lists gets a
direct command allocator, mapped constant pages and a local descriptor
cursor. Workers call `device_list_begin` and `device_list_close` with their
own context and record. Keep geometry, textures and pipelines stable while
the jobs run. After joining, pass the records in engine ring order to
`finish_lists`. It rejects incomplete, stale or duplicate records before
submission. `present` submits the clear, workers and final transitions in
one queue call. The back buffer fence protects all of that frame's storage.

The host test permutes record order across four threads. The Windows test
records three lists per frame and forces reverse recording on selected
readback frames. A depth test makes the center pixel depend on list order.

## Current limits

The caller still enumerates pipeline combinations before recording. The
runtime selects the fixed-semantics float-input variant with 2D textures.
Triangle lists, up to four streams, one RGBA8 target with D32/S8, a subset
of fixed state, RGBA8 uploads and constant tables are implemented. Sampler
tags become permanent heap entries during loading. Texture slots still
require DX12 texture objects supplied by the caller. Geometry publication
and sampler loading run on the submission thread during upload.
Rebind state for each recording and drain before destroying assets.

Game integration still needs material discovery, texture streaming, connection to
the game submission loop, inherited view state, streaming lifetimes, additional shader variants, other
primitives and render targets, attachment reads, queries and display settings.
Do not route missing operations through Vulkan.

## Offline game library conversion

The build script needs libzstd development files and also builds
`build/dx12/dx12-export`. With DXC on PATH, run

```bash
bash native/gfx/dx12/compile-library.sh build/dx12/dx12-export /path/to/shader-library /new/output-directory
```

Use a trusted library produced with the packed uint4 slot layout. The reader
never opens it for writing. The final `shaders.d1dx` contains DXIL, stage, 64-bit variant
key, fetch metadata and resource masks. Intermediate files retain keyed names. An unsupported shader or incomplete cache gives a nonzero exit.
Discard partial output after a failure. Keep game shaders outside the checkout.
