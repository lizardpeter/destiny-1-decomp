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

The initial device supports one RGBA8 target, a single vertex stream, a subset
of fixed state, RGBA8 uploads, constant buffer tables and point sampling. Remaining game work includes
binding the engine's device contexts and command lists, asset and descriptor
lifetimes, depth/stencil, multiple render targets,
attachment reads, remaining shader variants, queries and display settings.
Do not route missing operations through Vulkan.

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
