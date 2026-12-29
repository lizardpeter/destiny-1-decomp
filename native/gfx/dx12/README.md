# Direct3D 12 Windows game build

Build `d1-dx12.exe` separately from the default Vulkan `d1-native.exe`.
Both use the same game installation, configuration and save directory.
This experimental build still needs Windows gameplay validation.

From the repository root on Linux, build the offline tools as described
below. Keep DXC on PATH, set SDL2_ROOT to the extracted MinGW SDL2 directory
and export LLVM_MINGW pointing to the toolchain. Then run

```bash
cmake -S native -B build/game -G Ninja -DD1_DX12=ON -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE="$PWD/native/cmake/windows-llvm-mingw.cmake" \
  -DCMAKE_PREFIX_PATH="$SDL2_ROOT/x86_64-w64-mingw32"
cmake --build build/game --target d1-native
bash native/gfx/dx12/package-game.sh build/game/d1-dx12.exe /path/to/packages /path/to/eboot.bin build/dx12 /new/private/directory
```

Copy the executable and its adjacent `dx12` directory into a Windows
installation alongside `d1-native.cfg`. Run `d1-dx12.exe` with an existing
01.33 installation or specify `--game "D:\Destiny"` pointing to the
folder containing eboot.bin and packages. Leave d1-backend.exe in place
for local servers. Inspect d1-native.log after each run. Keep derived assets
private. The default build covers the full English 01.33
installation. It requires the 408 logical packages in the checked-in index
and the earlier patch files containing referenced blocks. The output
includes `dx12/patches.d1pt` and the patch stage inventory. Do not use
this build as evidence of gameplay parity. The older `--raster-test` invocation
also runs the full scan. Use `--pairs-only` only for a diagnostic subset
where every technique is a supported vertex/pixel pair.

## 01.33 package coverage

The full scan reads 340 neutral and 68 English package tables and verifies
the stored hashes of each block it consumes. On this installation it found

| Resource | Result |
| --- | --- |
| Texture layouts | 59,340 including 223 cubes, 6 volumes and 27,914 streamed textures |
| Raster techniques | 227,038 vertex/pixel or vertex-only records |
| Raster shader inputs | 38,165 package assets plus 26 executable built-ins |
| Tessellation | 3,967 technique records with 177 vertex, 180 hull and 79 domain DXIL variants |
| Development fallback package 0180 | 13 techniques resolved from original shader records |

Tessellation techniques have a local shader at byte 40, hull at 200,
domain at 360 and optional pixel at 680. Domain headers share subtype 9
with vertex shaders but have stage field 2 at byte 16. Ordinary vertex
input layouts cannot implement these stages. The development package still references the original tables for
013a, 0151 and 0154. Keep their patch-zero files available during conversion.
Five original shaders match current records byte for byte. The converter
imports the other 19 into the offline shader library. Missing references
and conflicting shader definitions abort the scan. This verifies the
material index only. Live engine binding still requires a Windows test.

### Mesh tessellation

The full build links 177 local, 123 hull and 79 domain shader assets by
technique. Hull variants specialize the input stride, output stride and
patch constant size. The offline compiler converts local writes into
control point outputs and hull writes into patch constants. A hull shader
with a barrier emits a separate control point phase. All scanned hull
headers use three input and output points and the 0x49 tessellation mode.
The domain shader uses barycentric inputs and the material's export table.
The renderer validates the DXIL stage and pixel key for every record.

P0214 passes the technique tag directly from the enhanced mesh draw to
the DX12 context. It keeps the original visibility decision point. When
a missing extra stream prevented the previous topology update, DX12 uses
the current material and still respects the renderer enable bit.
Run `python3 tests/replay/verify_mesh_draw.py EBOOT --dx12` to compare
draw order, material identity and index ranges. This mode counts stale
reference topologies separately and compares against the bound material.
Run without the flag for the unchanged reference comparison.

`dx12.exe --warp` exercises the packed patch pipeline with synthetic
data and checks pixels after unindexed, 16-bit and 32-bit indexed draws.
Validate real material constants, texture slots, displacement and winding
on Windows. Offline checks cannot establish visual equivalence. Other
engine draw sites still need an explicit technique identity to issue
patches. Do not infer a material from an ordinary triangle list.

Cube resources use a six-layer layout throughout the mip chain. The copy
step maps each mip and face to its D3D12 subresource. Vertex pipeline
selection maps integer declaration elements to actual shader input
locations. Cached variants include cube and volume bindings.

The offline compiler takes the game recompiler's intermediate SPIR-V in memory,
emits HLSL with SPIRV-Cross and builds shader model 6.0 DXIL with DXC. The
Windows device uses only DXIL, D3D12 and DXGI. No Vulkan device, loader, shared
surface or Vulkan shader runtime is involved.

## Build and validation

To build just the renderer archive, set LLVM_MINGW to the toolchain root,
put DXC on PATH and run `bash native/gfx/dx12/build-runtime.sh`. This emits
`build/dx12/libd1_dx12.a`. The host must provide native input and memory
mapping services. Link against D3D12 and DXGI. The archive includes the
precompiled gamma shaders. No test fixtures or Vulkan SDK are needed.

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
The cache keys include shader content, texture variants, layout and fixed state.
A new combination can incur pipeline creation cost on its first draw. Stencil references remain dynamic.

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
external `native_*` and `device_list_*` symbols with the Windows renderer
archive. Run `bash native/gfx/dx12/check-engine.sh` with the same
LLVM_MINGW and DX12_OUT settings to compile all enhanced engine graphics
units and list their remaining renderer imports in
`missing-graphics-calls.txt`. A separate check compares archive imports
against the host input and memory objects and checks frame pacing and
paired mip callbacks. All three reports must be empty. These are symbol
checks. The separate game build also checks the final executable imports.

Create one `dx12::Runtime` with the HWND, dimensions, adapter and sync
preferences, DXIL stream and optional D1TX stream. Start workers after
construction and join them before teardown. Each worker acquires its
context from the current engine device. Switching owners while a list or
publication is open is an error. Call `Device::begin` for clears and uploads before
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

## Package textures

On Linux x86-64 use the installed 01.33 files to index 2D, cube and supported volume layouts offline.

```bash
python3 tools/packages/dx12_textures.py /path/to/packages /path/to/eboot.bin textures.d1tx
```

The index contains dimensions, mip counts, format and storage layout by
package file hash. It contains no image payloads. The converter reports
skipped formats. A loader using remapped handles must call
`texture_index.associate(handle, file_hash)` before first publication.
The upload phase checks the supplied mapping, unpacks the resident chain
and records GPU copies. Repointing an existing image retains its slot.
Paired updates publish only at mip apply. Dropping the high mip copies
the remaining levels on the GPU without touching released engine memory.
The host round-trip test uses synthetic headers, RGBA, BC1 and BC7.

## Geometry

Static vertex and index creation publishes device-local storage during
upload. Each dynamic vertex write gets a fresh mapped allocation under
the same handle. Already recorded streams keep their old GPU addresses
until the frame fence completes. The device caches up to 64 MiB of
retired allocations by exact requested size.

The Windows test records one view and three worker lists. It exercises
ring wraparound, reverse recording, inherited bindings, stale views,
texture replacement, split BC1 uploads, inline triangles, quads, clear
masks, flip events and completion labels. The host tests independently
exercise ring gaps, duplicate records, index expansion and texture layouts.

The engine selects point lists, line lists and strips, triangle lists,
fans and strips, rectangles and quads. Strip pipelines use the bound index
width for restart. Fans expand to triangles with a new anchor after each
restart. Indexed quads use the engine's original vertex indices. The
backend retains a CPU copy of each index buffer for these expansions.
The expanded indices live in a fence-owned upload page. Ordinary quad
draws still use the shared GPU index buffer.

## Render passes and visibility

Each frame owns up to 256 target fills. Reusing a record ID preserves
previous fills until the frame fence. Bind up to four contiguous colors
and optional D32/S8 depth. Prepare pipelines for the corresponding format
set, depth bias and primitive class. Each pass returns offscreen attachments
to shader-read state before another list uses them. Whole copies support
matching surfaces including depth/stencil. Region copies require matching
color formats. When a sampled texture aliases an active offscreen color target, the
device copies its contents to a private texture before the draw. Slots
that alias the same target share a copy. The next draw restores the
original bindings. Depth and stencil feedback copy the whole depth resource
and use separate float and unsigned shader views. Display sampling copies
the back buffer into the frame's gamma source before the consuming draw.
Masked stencil clears draw a fullscreen triangle with color writes disabled.
The Windows fixture checks the preserved stencil bits and exercises the
feedback copies. Real scene output still requires validation on Windows.

Package version 2 stores vertex output masks. Rebuild older packages.
The compiler generates one geometry shader per distinct output mask for
three-vertex rectangles. It computes the fourth corner and exported
attributes before emitting a four-vertex strip. The device creates these
pipelines during preparation.

Each frame supports 1024 occlusion queries. Begin and end must be paired
on one command list. Predicate draws require a resolved query earlier in
submission order in the same frame. The GPU evaluates the predicate. The
completion thread publishes CPU results after the fence using the engine
mapping identity. The Windows pixel test covers a zero-sample predicate,
positive samples, offscreen passes, two color attachments and copies.

Each color slice gets a separate 2D resource and binding, within the
256-fill frame budget. The engine's saved binding survives later slice
selection. CPU writes take a pitched snapshot at unlock. Readback keeps
the destination mapping identity, copies visible row bytes after fence
completion in submission order and leaves padding untouched. Remapped
destinations receive no writes.

## Display and pacing

SDR gamma 1 bypasses postprocessing. Other positive exponents use a
frame-owned copy and fullscreen DXIL pass before readback and Present.
DX12 carries the input start and queue-ready times with the submitted
fence. The completion worker feeds the frame line both renderers share
(`src/frame_line.h`), which starts a frame so that it is ready when the GPU
gets free and starts none while one lies ready. NVIDIA Reflex, AMD Anti-Lag 2
or Intel Xe Low Latency take that over where the driver has them (`latency.h`,
`docs/low-latency.md`); put Intel's `libxell.dll` next to the executable. The swapchain has Windows' frame latency waitable object at
a depth of one: with vsync the submitting thread waits for it right before
the mouse is latched and the lists are sent, so one frame at most waits for
the display.

## Camera late latching

The submitting thread samples native mouse totals immediately before
ExecuteCommandLists and updates the registered constant rows in mapped
upload memory. This is CPU late latching. Input arriving after submission
will affect a later frame. A frame supports 64 scenes and each worker
can register 32768 rows. Only rows within that list's current constant
allocations qualify. Rejected rows retain the original engine values.

The Windows test substitutes a fixed mouse sample. Its solid draw must
inherit a constant that changes from black to red at submission. Host
tests cover stale tickets, rejected ranges, counter wrap and clamping.

## Current limits

The host installs the DX12 runtime on the SDL window and presents through
DXGI. Menu, stats and notifications are composited in the final pass.
Resource publication is serialized with upload submission. Resources
released while recording remain alive through their frame fence.

The separate startup check only covers three packages and built-ins.
Live patch bindings, remapped package handles and array sampling still require
work or verification. Depth bounds require adapter support. Missing
variants fail explicitly. Validate actual game frames and level changes
on Windows before treating this as a gameplay release.

## Offline game library conversion

The test build produces `dx12-import` and `dx12-export`. To check the
three 01.33 startup packages with DXC on PATH, run

```bash
bash native/tests/dx12_startup.sh /path/to/packages /path/to/eboot.bin build/dx12
```

This reads the package ID from the unnumbered startup file header, checks
stored block hashes, and pairs vertex and pixel headers with their payloads.
The importer bounds fetch instructions by the stored bytes. After DXC runs,
`dx12-import --verify` registers each input again and checks its runtime
lookup, required rectangle shader and technique references. This test deletes the temporary
stream, library and compiled output on exit.

For a selective scan, repeat `--package` or omit it to scan the directory.
Use a new working directory outside the repository.

```bash
set -eo pipefail
python3 -B tools/packages/dx12_shaders.py "$packages" "$eboot" --builtins --materials "$work/materials.d1mt" >"$work/input.stream"
build/dx12/dx12-import "$work/game.library" <"$work/input.stream"
bash native/gfx/dx12/compile-library.sh build/dx12/dx12-export "$work/game.library" "$work/output"
build/dx12/dx12-import --verify "$work/output/shaders.d1dx" "$work/materials.d1mt" <"$work/input.stream"
```

The three startup packages (0042, 0049, 0179) contain 333 vertex and pixel
assets. The 01.33 executable adds 26 built-ins. The combined test produced
486 game variants and one generated rectangle shader. All 487 passed DXIL
validation. The texture index covered all 60 startup layouts. DXC emitted bit-shift and gradient
warnings for some wave-sensitive pixel shaders. Verify those on hardware.

The optional D1MT index contains material, vertex and pixel tag hashes.
The startup scan found 297 shader pairs and two vertex-only techniques.
The latter retain the absent pixel tag (UINT32_MAX). Include all referenced
packages when verifying the index. During asset loading, pass a tag lookup
that returns registered engine shaders to `Pipelines::prepare_material`.
The caller still supplies the layout, fixed state and attachment formats.
No package scan, shader compilation or tag resolution runs in the draw.

The build script needs libzstd development files and also builds
`build/dx12/dx12-export`. With DXC on PATH, run

```bash
bash native/gfx/dx12/compile-library.sh build/dx12/dx12-export /path/to/shader-library /new/output-directory
```

Use a trusted library produced with the packed uint4 slot layout. The reader
never opens it for writing. The final `shaders.d1dx` contains DXIL, stage, 64-bit variant
key, fetch metadata and resource masks. Intermediate files retain keyed names. An unsupported shader or incomplete cache gives a nonzero exit.
Discard partial output after a failure. Keep game shaders outside the checkout.
