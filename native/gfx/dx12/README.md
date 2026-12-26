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

## Recording and submission

The enhanced device source now has a compile-time `D1_DX12` path for
frame begin, view save and submission. The build compiles that translation
unit separately. It writes `missing-device-calls.txt` by comparing its
external `native_*` and `device_list_*` symbols with the Windows test
executable. This check covers that one translation unit. The game executable
still links the Vulkan runtime.

Create a `Display` for the main window's device and keep it alive until
all jobs finish. Call `Device::begin` for clears and uploads before
`native_dx12_frame_begin`. Without an upload phase the latter opens the
frame itself. Each of up to 32 lists owns a direct command allocator, mapped
upload pages and a descriptor cursor. Keep geometry, textures and prepared
pipelines stable during recording. A saved view holds constants, resource
bindings and viewport by value. Inheritance checks the frame generation
before using any GPU addresses. Rebind geometry and shaders on each worker.

The engine queues records in submission order. Workers close before
publishing readiness. Under the engine submit lock, `native_dx12_finish_frame`
waits for a complete prefix through the first final close by returning false
on a gap. It validates every ticket before consuming the ring. The frame
submits in a single queue call, including uploads, clears and presentation
transitions. A completion thread waits on the queue fence before publishing
the engine label and waking event waiters. Keep label storage alive until
`native_wait_flips_done`. The reported timestamp is when software observed
GPU completion. Physical display latency requires a separate measurement.

## Engine textures

Create and update textures on the upload thread within a context. Engine
objects store a generation and descriptor slot that survive by-value copies.
Eviction invalidates copies immediately. The frame fence protects both the
resource and its descriptor before reuse. Linear rows support stride zero
for repeated rows and padded source pitches. The gear builder supplies
linear BC1 through BC7 blocks with explicit mip ranges. Supply every mip
before sampling. The resource uses the engine's component selectors.

The Windows test records one view and three worker lists. It exercises
ring wraparound, reverse recording, inherited bindings, stale views,
texture replacement, split BC1 uploads, inline triangles, quads, clear
masks, flip events and completion labels. The host tests independently
exercise ring gaps, duplicate records, quad indices and texture layouts.

## Current limits

The test prepares material combinations explicitly. The current shader
variant uses fixed semantics, float inputs and 2D textures. The device draws
triangle lists and non-indexed quad lists with up to four streams into one
RGBA8 target with D32/S8. Partial stencil write masks need a separate clear
pass. Engine-created textures and the gear builder are distinct from the
package streaming system, which still needs DX12 asset ingestion.

Game launch requires the remaining device calls, runtime startup and
context ownership on game threads, material discovery, additional shader
variants, offscreen targets and attachment reads, GPU queries, and the
remaining platform integrations. The normal game build has no DX12
selector. Do not route missing operations through Vulkan.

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
