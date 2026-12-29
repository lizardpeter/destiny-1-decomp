#!/usr/bin/env bash
# From the checkout root. Run in an empty output directory via DX12_OUT.
set -euo pipefail
root=$PWD
bash native/tests/dx12_package.sh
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
assets=("$gfx/dx12/assets.cpp" "$gfx/backend/engine_shaders.cpp" "$gfx/gcn_decode.cpp")
includes=(-I"$root/include" -I"$root/native/src" -I"$gfx")
g++ -std=c++20 -O0 -c "${includes[@]}" -I"$SPIRV_CROSS" -DD1_RECOMPILER_HASH='"dx12-test"' \
    "$SPIRV_CROSS"/{spirv_cross,spirv_parser,spirv_cross_parsed_ir,spirv_cfg,spirv_glsl,spirv_hlsl}.cpp \
    "$gfx"/{spirv,recompile,own_programs}.cpp "$gfx/dx12/shader.cpp" "$gfx/backend/shader_library.cpp" "${assets[@]}"
g++ -std=c++20 "${includes[@]}" "$tests/dx12_shaders.cpp" ./*.o -lzstd -o shaders
g++ -std=c++20 -pthread -I"$gfx" "$gfx/dx12/export.cpp" ./*.o -lzstd -o "$out/dx12-export"
g++ -std=c++20 "${includes[@]}" "$gfx/dx12/import.cpp" "$root/src/evil/shared/engine/source/engine/gfx/fetch_shader.cpp" ./*.o -lzstd -o "$out/dx12-import"
g++ -std=c++20 -I"$gfx" "$gfx/dx12/control_points.cpp" shader.o spirv_*.o recompile.o own_programs.o spirv.o gcn_decode.o -o "$out/dx12-points"
g++ -std=c++20 -I"$gfx" "$gfx/dx12/patch_stages.cpp" gcn_decode.o -o "$out/dx12-patches"
g++ -std=c++20 -I"$gfx" "$tests/dx12_patch_library.cpp" -o "$out/dx12-check-patches"
./shaders
"$out/dx12-import" imported.library <fixture.stream
head -c -1 fixture.stream >truncated.stream
if "$out/dx12-import" truncated.library <truncated.stream; then exit 1; fi
test ! -e truncated.library
sha256sum imported.library >before
bash "$gfx/dx12/compile-library.sh" "$out/dx12-export" imported.library compiled
"$out/dx12-import" --verify compiled/shaders.d1dx <fixture.stream
# Regression: a valid DXIL container may still be impossible to link to
# the fixed vertex and domain outputs. DXC packs TEXCOORD3 into register 0.
mkdir sparse
cp compiled/*.dxil sparse/
printf '%s\n' 'float4 main(float4 v : TEXCOORD3) : SV_Target { return v; }' >sparse.hlsl
for pixel in sparse/*.ps.dxil; do
    dxc -E main -T ps_6_0 -Fo "$pixel" sparse.hlsl
done
if "$out/dx12-export" imported.library sparse --pack 2>sparse.log; then exit 1; fi
grep -q 'DXIL register mismatch for TEXCOORD3' sparse.log
test ! -e sparse/shaders.d1dx
sha256sum -c before
head -c -1 fixture.library >bad.library
if "$out/dx12-export" bad.library invalid; then exit 1; fi
g++ -std=c++20 -Wall -Wextra -Werror -O2 "${includes[@]}" "$tests/dx12_library.cpp" assets.o engine_shaders.o gcn_decode.o -o library-test
./library-test compiled/shaders.d1dx
cp compiled/shaders.d1dx "$out/"
cd "$out"
bash "$tests/dx12_patch.sh" "$work"
DX12_OUT="$out" bash "$gfx/dx12/build-runtime.sh"
"$LLVM_MINGW/bin/x86_64-w64-mingw32-clang++" -std=c++20 -DD1_DX12 -Wall -Werror -static \
    "${includes[@]}" -I"$root/enhanced/evil/shared/engine/source" \
    -I"$work" "$tests/dx12_device.cpp" libd1_dx12.a -ld3d12 -ldxgi -o dx12.exe
"$LLVM_MINGW/bin/llvm-objdump" -p dx12.exe >imports.txt
if grep -qi 'DLL Name:.*vulkan' imports.txt; then exit 1; fi

# Compile the enhanced device layer separately. Track the actual external
# renderer calls still missing in this executable, including ABI mismatches.
export LC_ALL=C
"$LLVM_MINGW/bin/x86_64-w64-mingw32-clang++" -std=c++20 -DD1_DX12 \
    "${includes[@]}" -I"$root/src" -c "$root/enhanced/evil/shared/engine/source/engine/gfx/device_context.cpp" -o "$work/engine.o"
nm="$LLVM_MINGW/bin/llvm-nm"
"$nm" --undefined-only --format=just-symbols "$work/engine.o" | grep -E '^_ZN2d1[0-9]+(native_|device_list_)' | sort -u >"$work/required"
"$nm" --defined-only --format=just-symbols libd1_dx12.a | sort -u >"$work/defined"
comm -23 "$work/required" "$work/defined" | "$LLVM_MINGW/bin/llvm-cxxfilt" >missing-device-calls.txt
if grep -E 'native_(device_capture_record|queue_submit|dx12_)' missing-device-calls.txt; then exit 1; fi
printf 'Enhanced device calls still unlinked: %s of %s\n' "$(wc -l <missing-device-calls.txt)" "$(wc -l <"$work/required")"
