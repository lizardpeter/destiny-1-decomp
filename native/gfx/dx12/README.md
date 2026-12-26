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
`build/dx12/dx12.exe` and its three adjacent DXIL files together to Windows.
From that directory run `.\dx12.exe` on hardware or `.\dx12.exe --warp`
on software. The test uses a hidden window. It checks the clear and center
pixels after drawing indexed and textured geometry, before and after resize.
It uses synthetic gfx7 shaders and no game files.

The Windows test now enters the same enhanced draw, shader, layout,
viewport and constant allocation functions as the game. Link-time definitions
of the device calls in context.cpp record D3D12 commands. The test supplies
prepared materials, synthetic geometry and one recording context. It exercises
16-bit to 32-bit index buffer replacement, a stencil rejection and a depth
rejection. The Linux entry-point test checks the host ABI and arguments only.

The device supports triangle lists, up to four vertex streams, one RGBA8
target with D32/S8, a subset of fixed state, RGBA8 uploads, constant tables
and point sampling. Buffer publication and release currently require an active
recording scope on one thread. Bindings must be set anew for each recording.
The caller must drain before destroying persistent assets. Do not pass retail
shader pointers into the test backend. It expects a prepared VertexProgram
and Material, with the pipeline built before recording.

Remaining work includes engine material creation and selection, worker list
ordering, cross-thread asset lifetimes, other primitives and render targets,
attachment reads, queries, shader variants and display settings. Do not route
missing operations through Vulkan.

## Offline game library conversion

The build script needs libzstd development files and also builds
`build/dx12/dx12-export`. With DXC on PATH, run

```bash
bash native/gfx/dx12/compile-library.sh build/dx12/dx12-export /path/to/shader-library /new/output-directory
```

Use a trusted library produced with the packed uint4 slot layout. The reader
never opens it for writing. Output filenames preserve the 64-bit variant key
and stage. An unsupported shader or incomplete cache gives a nonzero exit.
Discard partial output after a failure. Keep game shaders outside the checkout.
