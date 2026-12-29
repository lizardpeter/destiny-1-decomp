#!/usr/bin/env bash
# Build the Windows backend independently. No test fixture or Vulkan SDK.
set -euo pipefail
: "${LLVM_MINGW:?path to llvm-mingw}"
root=$(cd "$(dirname "$0")/../../.." && pwd)
out=${DX12_OUT:-"$root/build/dx12"}
mkdir -p "$out"
out=$(cd "$out" && pwd)
tools=$(cd "$LLVM_MINGW/bin" && pwd)
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
cd "$work"
gfx="$root/native/gfx"
dxc -T vs_6_0 -E vertex -Vn gamma_vs -Fh gamma_vs.h "$gfx/dx12/gamma.hlsl"
dxc -T ps_6_0 -E pixel -Vn gamma_ps -Fh gamma_ps.h "$gfx/dx12/gamma.hlsl"
"$tools/x86_64-w64-mingw32-clang++" -std=c++20 -O2 -DD1_DX12 -Wall -Werror -c \
    -I. -I"$root/include" -I"$root/native/src" -I"$gfx" \
    "$gfx"/dx12/{assets,context,device,display,gamma,latency,package,queries,targets}.cpp \
    "$gfx"/{backend/engine_shaders,gcn_decode,assets/tiling}.cpp
"$tools/llvm-ar" rcs libd1_dx12.a ./*.o
mv libd1_dx12.a "$out/"
