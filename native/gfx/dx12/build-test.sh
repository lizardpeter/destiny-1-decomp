#!/usr/bin/env bash
# From the checkout root. Run in an empty output directory via DX12_OUT.
set -euo pipefail
root=$PWD
: "${SPIRV_CROSS:?path to SPIRV-Cross 7affe74d77f93a622bb5002789d5332d32e512ee}"
: "${LLVM_MINGW:?path to llvm-mingw}"
mkdir -p "${DX12_OUT:-build/dx12}"
cd "${DX12_OUT:-build/dx12}"
gfx="$root/native/gfx"
tests="$root/native/tests"
g++ -std=c++20 -O0 -I"$SPIRV_CROSS" -DD1_RECOMPILER_HASH='"dx12-test"' \
    "$SPIRV_CROSS"/{spirv_cross,spirv_parser,spirv_cross_parsed_ir,spirv_cfg,spirv_glsl,spirv_hlsl}.cpp \
    "$gfx"/{spirv,gcn_decode,recompile}.cpp "$gfx/dx12/shader.cpp" "$tests/dx12_shaders.cpp" -o shaders
./shaders
dxc -E main -T vs_6_0 -Fo mesh.dxil mesh.hlsl
dxc -E main -T ps_6_0 -Fo color.dxil color.hlsl
dxc -E main -T ps_6_0 -Fo sample.dxil sample.hlsl
"$LLVM_MINGW/bin/x86_64-w64-mingw32-clang++" -std=c++20 -Wall -static \
    "$gfx/dx12/device.cpp" "$tests/dx12_device.cpp" -ld3d12 -ldxgi -o dx12.exe
"$LLVM_MINGW/bin/llvm-objdump" -p dx12.exe >imports.txt
if grep -qi 'DLL Name:.*vulkan' imports.txt; then exit 1; fi
