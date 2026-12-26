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
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
out=$PWD
cd "$work"
g++ -std=c++20 -O0 -c -I"$gfx" -I"$SPIRV_CROSS" -DD1_RECOMPILER_HASH='"dx12-test"' \
    "$SPIRV_CROSS"/{spirv_cross,spirv_parser,spirv_cross_parsed_ir,spirv_cfg,spirv_glsl,spirv_hlsl}.cpp \
    "$gfx"/{spirv,gcn_decode,recompile}.cpp "$gfx/dx12/shader.cpp" "$gfx"/backend/{engine_shaders,shader_library}.cpp
g++ -std=c++20 -I"$gfx" "$tests/dx12_shaders.cpp" ./*.o -lzstd -o shaders
g++ -std=c++20 -I"$gfx" "$gfx/dx12/export.cpp" ./*.o -lzstd -o "$out/dx12-export"
./shaders
sha256sum fixture.library >before
bash "$gfx/dx12/compile-library.sh" "$out/dx12-export" fixture.library compiled
sha256sum -c before
head -c -1 fixture.library >bad.library
if "$out/dx12-export" bad.library invalid; then exit 1; fi
cp compiled/0000000000000001.vs.dxil "$out/mesh.dxil"
cp compiled/0000000000000002.ps.dxil "$out/color.dxil"
cp compiled/0000000000000003.ps.dxil "$out/sample.dxil"
cd "$out"
"$LLVM_MINGW/bin/x86_64-w64-mingw32-clang++" -std=c++20 -Wall -static \
    -I"$root/include" -I"$root/native/src" -I"$gfx" -I"$root/enhanced/evil/shared/engine/source" \
    "$gfx/dx12/device.cpp" "$gfx/dx12/context.cpp" "$tests/dx12_device.cpp" -ld3d12 -ldxgi -o dx12.exe
"$LLVM_MINGW/bin/llvm-objdump" -p dx12.exe >imports.txt
if grep -qi 'DLL Name:.*vulkan' imports.txt; then exit 1; fi
